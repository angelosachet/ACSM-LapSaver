#include "stdafx.h"
#include "gui.h"
#include "logger.h"

#include <d3d11.h>
#pragma comment(lib, "d3d11.lib")

#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

// Forward declare message handler from imgui_impl_win32.cpp
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// Static pointer for WndProc callback
static GUI* g_guiInstance = nullptr;

GUI::GUI()
	: m_hwnd(nullptr), m_width(800), m_height(600), m_running(false),
	  m_pd3dDevice(nullptr), m_pd3dDeviceContext(nullptr),
	  m_pSwapChain(nullptr), m_mainRenderTargetView(nullptr),
	  m_wsConnected(false), m_acConnected(false), m_bestLapTimeMs(INT_MAX),
	  m_broadcaster(nullptr), m_wsEnabled(false),
	  m_trackMap(nullptr), m_isRecordingTrack(false)
{
	g_guiInstance = this;
	memset(m_eventName, 0, sizeof(m_eventName));
	m_trackMap = new TrackMap();
}

GUI::~GUI()
{
	Stop();
	g_guiInstance = nullptr;
	
	if (m_trackMap)
	{
		delete m_trackMap;
		m_trackMap = nullptr;
	}
}

bool GUI::Initialize(int width, int height)
{
	m_width = width;
	m_height = height;

	// Register window class
	WNDCLASSEXW wc = {};
	wc.cbSize = sizeof(WNDCLASSEXW);
	wc.style = CS_CLASSDC;
	wc.lpfnWndProc = WndProc;
	wc.hInstance = GetModuleHandle(nullptr);
	wc.lpszClassName = L"ACLapSaverGUI";
	wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
	wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
	RegisterClassExW(&wc);

	// Create window
	m_hwnd = CreateWindowW(
		wc.lpszClassName,
		L"AC Lap Saver - Dashboard",
		WS_OVERLAPPEDWINDOW,
		100, 100, m_width, m_height,
		nullptr, nullptr, wc.hInstance, nullptr
	);

	if (!m_hwnd)
	{
		Logger::Error("[GUI]", "Failed to create window");
		return false;
	}

	// Initialize Direct3D
	if (!CreateDeviceD3D(m_hwnd))
	{
		CleanupDeviceD3D();
		UnregisterClassW(wc.lpszClassName, wc.hInstance);
		Logger::Error("[GUI]", "Failed to create D3D device");
		return false;
	}

	// Show window
	ShowWindow(m_hwnd, SW_SHOWDEFAULT);
	UpdateWindow(m_hwnd);

	// Setup Dear ImGui context
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO& io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

	// Setup Dear ImGui style (dark racing theme)
	ImGui::StyleColorsDark();
	ImGuiStyle& style = ImGui::GetStyle();
	style.WindowRounding = 8.0f;
	style.FrameRounding = 4.0f;
	style.GrabRounding = 4.0f;
	style.Colors[ImGuiCol_WindowBg] = ImVec4(0.1f, 0.1f, 0.12f, 1.0f);
	style.Colors[ImGuiCol_Header] = ImVec4(0.2f, 0.4f, 0.8f, 0.8f);
	style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.3f, 0.5f, 0.9f, 0.8f);
	style.Colors[ImGuiCol_Button] = ImVec4(0.2f, 0.4f, 0.8f, 0.8f);
	style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.3f, 0.5f, 0.9f, 0.9f);

	// Setup Platform/Renderer backends
	ImGui_ImplWin32_Init(m_hwnd);
	ImGui_ImplDX11_Init(m_pd3dDevice, m_pd3dDeviceContext);

	m_running = true;
	Logger::Success("[GUI]", "GUI initialized successfully");
	return true;
}

void GUI::Run()
{
	MSG msg;
	ZeroMemory(&msg, sizeof(msg));

	while (m_running && msg.message != WM_QUIT)
	{
		if (PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE))
		{
			TranslateMessage(&msg);
			DispatchMessage(&msg);
			continue;
		}

		RenderFrame();
	}

	// Cleanup
	ImGui_ImplDX11_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();

	CleanupDeviceD3D();
	DestroyWindow(m_hwnd);
	UnregisterClassW(L"ACLapSaverGUI", GetModuleHandle(nullptr));
}

void GUI::Stop()
{
	m_running = false;
	if (m_hwnd)
	{
		PostMessage(m_hwnd, WM_CLOSE, 0, 0);
	}
}

void GUI::UpdateLapData(const LapData& data)
{
	std::lock_guard<std::mutex> lock(m_dataMutex);
	m_currentLapData = data;
}

void GUI::UpdateConnectionStatus(bool wsConnected, bool acConnected)
{
	std::lock_guard<std::mutex> lock(m_dataMutex);
	m_wsConnected = wsConnected;
	m_acConnected = acConnected;
}

void GUI::AddLapToHistory(int lapNumber, int lapTimeMs, bool isValid)
{
	std::lock_guard<std::mutex> lock(m_dataMutex);

	LapHistoryEntry entry;
	entry.lapNumber = lapNumber;
	entry.lapTimeMs = lapTimeMs;
	entry.lapTimeFormatted = FormatLapTime(lapTimeMs);
	entry.isValid = isValid;
	entry.isBest = false;

	// Check if best lap
	if (isValid && lapTimeMs < m_bestLapTimeMs)
	{
		m_bestLapTimeMs = lapTimeMs;
		entry.isBest = true;

		// Update previous best
		for (auto& lap : m_lapHistory)
		{
			lap.isBest = false;
		}
	}

	m_lapHistory.push_back(entry);
}

void GUI::SetBroadcaster(WebSocketBroadcaster* broadcaster)
{
	m_broadcaster = broadcaster;
}

void GUI::SetWebSocketToggleCallback(std::function<void(bool, const std::string&)> callback)
{
	m_onWebSocketToggle = callback;
}

std::string GUI::GetEventName() const
{
	return std::string(m_eventName);
}

void GUI::SetInitialWsEnabled(bool enabled)
{
	m_wsEnabled = enabled;
}

void GUI::SetInitialEventName(const std::string& name)
{
	strncpy_s(m_eventName, name.c_str(), sizeof(m_eventName) - 1);
	m_eventName[sizeof(m_eventName) - 1] = '\0';
}

bool GUI::IsWsEnabled() const
{
	return m_wsEnabled;
}

void GUI::RenderFrame()
{
	// Start the Dear ImGui frame
	ImGui_ImplDX11_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();

	// Get data snapshot
	LapData lapData;
	bool wsConnected, acConnected;
	{
		std::lock_guard<std::mutex> lock(m_dataMutex);
		lapData = m_currentLapData;
		wsConnected = m_wsConnected;
		acConnected = m_acConnected;
	}

	// Main window
	ImGui::SetNextWindowPos(ImVec2(0, 0));
	ImGui::SetNextWindowSize(ImVec2((float)m_width, (float)m_height));
	ImGui::Begin("AC Lap Saver", nullptr, 
		ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | 
		ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar);

	// Title bar with connection status
	RenderConnectionStatus();

	ImGui::Separator();
	ImGui::Spacing();

	// Layout: Settings on top-left, Track Map on top-right
	float topHeight = 180.0f;
	
	// Top left - WebSocket Settings
	ImGui::BeginChild("TopLeftPanel", ImVec2(m_width * 0.5f - 10, topHeight), true);
	RenderSettings();
	ImGui::EndChild();

	ImGui::SameLine();

	// Top right - Track Map
	ImGui::BeginChild("TopRightPanel", ImVec2(0, topHeight), true);
	RenderTrackMap();
	ImGui::EndChild();

	ImGui::Spacing();

	// Bottom layout: Dashboard on left, Lap History on right
	float remainingHeight = (float)m_height - topHeight - 80.0f;
	
	ImGui::BeginChild("LeftPanel", ImVec2(m_width * 0.6f, remainingHeight), true);
	RenderDashboard();
	ImGui::EndChild();

	ImGui::SameLine();

	ImGui::BeginChild("RightPanel", ImVec2(0, remainingHeight), true);
	RenderLapHistory();
	ImGui::EndChild();

	ImGui::End();

	// Rendering
	ImGui::Render();
	const float clear_color[4] = { 0.05f, 0.05f, 0.08f, 1.0f };
	m_pd3dDeviceContext->OMSetRenderTargets(1, &m_mainRenderTargetView, nullptr);
	m_pd3dDeviceContext->ClearRenderTargetView(m_mainRenderTargetView, clear_color);
	ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

	m_pSwapChain->Present(1, 0); // VSync
}

void GUI::RenderDashboard()
{
	LapData data;
	{
		std::lock_guard<std::mutex> lock(m_dataMutex);
		data = m_currentLapData;
	}

	// Convert wstring to string for display
	std::string playerName, carModel, track;
	if (!data.playerName.empty())
	{
		int size = WideCharToMultiByte(CP_UTF8, 0, data.playerName.c_str(), -1, nullptr, 0, nullptr, nullptr);
		playerName.resize(size);
		WideCharToMultiByte(CP_UTF8, 0, data.playerName.c_str(), -1, &playerName[0], size, nullptr, nullptr);
	}
	if (!data.carModel.empty())
	{
		int size = WideCharToMultiByte(CP_UTF8, 0, data.carModel.c_str(), -1, nullptr, 0, nullptr, nullptr);
		carModel.resize(size);
		WideCharToMultiByte(CP_UTF8, 0, data.carModel.c_str(), -1, &carModel[0], size, nullptr, nullptr);
	}
	if (!data.track.empty())
	{
		int size = WideCharToMultiByte(CP_UTF8, 0, data.track.c_str(), -1, nullptr, 0, nullptr, nullptr);
		track.resize(size);
		WideCharToMultiByte(CP_UTF8, 0, data.track.c_str(), -1, &track[0], size, nullptr, nullptr);
	}

	// Header
	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.4f, 0.8f, 1.0f, 1.0f));
	ImGui::Text("TELEMETRY DASHBOARD");
	ImGui::PopStyleColor();
	ImGui::Separator();
	ImGui::Spacing();

	// Driver info
	ImGui::Text("Driver: %s", playerName.empty() ? "---" : playerName.c_str());
	ImGui::Text("Car: %s", carModel.empty() ? "---" : carModel.c_str());
	ImGui::Text("Track: %s", track.empty() ? "---" : track.c_str());
	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();

	// Speed - Big display
	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.2f, 1.0f, 0.4f, 1.0f));
	ImGui::SetWindowFontScale(3.0f);
	ImGui::Text("%d", (int)data.speedKmh);
	ImGui::SetWindowFontScale(1.0f);
	ImGui::SameLine();
	ImGui::Text("km/h");
	ImGui::PopStyleColor();

	ImGui::Spacing();

	// RPM Bar
	float rpmPercent = (data.maxRpm > 0) ? (float)data.rpm / data.maxRpm : 0.0f;
	ImVec4 rpmColor = (rpmPercent > 0.9f) ? ImVec4(1.0f, 0.2f, 0.2f, 1.0f) :
					  (rpmPercent > 0.7f) ? ImVec4(1.0f, 0.8f, 0.2f, 1.0f) :
					  ImVec4(0.2f, 0.8f, 0.2f, 1.0f);
	ImGui::PushStyleColor(ImGuiCol_PlotHistogram, rpmColor);
	ImGui::ProgressBar(rpmPercent, ImVec2(-1, 25), "");
	ImGui::PopStyleColor();
	ImGui::Text("RPM: %d / %d", data.rpm, data.maxRpm);

	ImGui::Spacing();

	// Gear
	ImGui::Text("Gear: ");
	ImGui::SameLine();
	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.8f, 0.2f, 1.0f));
	ImGui::SetWindowFontScale(2.0f);
	if (data.gear == 0)
		ImGui::Text("N");
	else if (data.gear == -1)
		ImGui::Text("R");
	else
		ImGui::Text("%d", data.gear);
	ImGui::SetWindowFontScale(1.0f);
	ImGui::PopStyleColor();

	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();

	// Pedals
	ImGui::Text("Throttle:");
	ImGui::SameLine(100);
	ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.2f, 0.8f, 0.2f, 1.0f));
	ImGui::ProgressBar(data.gas, ImVec2(200, 20), "");
	ImGui::PopStyleColor();

	ImGui::Text("Brake:");
	ImGui::SameLine(100);
	ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.8f, 0.2f, 0.2f, 1.0f));
	ImGui::ProgressBar(data.brake, ImVec2(200, 20), "");
	ImGui::PopStyleColor();

	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();

	// Fuel
	float fuelPercent = (data.maxFuel > 0) ? data.fuel / data.maxFuel : 0.0f;
	ImGui::Text("Fuel: %.1f / %.1f L (%.0f%%)", data.fuel, data.maxFuel, fuelPercent * 100);
	ImGui::PushStyleColor(ImGuiCol_PlotHistogram, 
		(fuelPercent < 0.2f) ? ImVec4(1.0f, 0.3f, 0.3f, 1.0f) : ImVec4(0.3f, 0.6f, 0.9f, 1.0f));
	ImGui::ProgressBar(fuelPercent, ImVec2(-1, 15), "");
	ImGui::PopStyleColor();

	ImGui::Spacing();

	// Clutch
	ImGui::Text("Clutch:");
	ImGui::SameLine(100);
	ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.6f, 0.6f, 0.2f, 1.0f));
	ImGui::ProgressBar(data.clutch, ImVec2(200, 20), "");
	ImGui::PopStyleColor();

	ImGui::Spacing();

	// Steering Angle
	float steerNormalized = (data.steerAngle + 1.0f) / 2.0f; // -1 to 1 -> 0 to 1
	ImGui::Text("Steering: %.1f deg", data.steerAngle * 180.0f);
	ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.4f, 0.7f, 0.9f, 1.0f));
	ImGui::ProgressBar(steerNormalized, ImVec2(200, 15), "");
	ImGui::PopStyleColor();

	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();

	// Session info
	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.4f, 0.8f, 1.0f, 1.0f));
	ImGui::Text("SESSION INFO");
	ImGui::PopStyleColor();
	ImGui::Spacing();

	// Position
	ImGui::Text("Position: %d", data.position);
	
	// Pit Status
	if (data.isInPit)
	{
		ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "IN PIT");
	}
	else
	{
		ImGui::TextColored(ImVec4(0.2f, 0.8f, 0.2f, 1.0f), "ON TRACK");
	}

	// Session Time Left
	if (data.sessionTimeLeft > 0)
	{
		int totalSeconds = (int)data.sessionTimeLeft;
		int hours = totalSeconds / 3600;
		int minutes = (totalSeconds % 3600) / 60;
		int seconds = totalSeconds % 60;
		if (hours > 0)
			ImGui::Text("Session Time: %d:%02d:%02d", hours, minutes, seconds);
		else
			ImGui::Text("Session Time: %d:%02d", minutes, seconds);
	}

	// Track Progress
	ImGui::Text("Track Progress: %.1f%%", data.normalizedCarPosition * 100.0f);
	ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.5f, 0.8f, 0.5f, 1.0f));
	ImGui::ProgressBar(data.normalizedCarPosition, ImVec2(-1, 10), "");
	ImGui::PopStyleColor();

	// Track Length
	if (data.trackLength > 0)
	{
		ImGui::Text("Track Length: %.2f km", data.trackLength / 1000.0f);
	}

	// Status
	const char* statusStr = "Unknown";
	switch (data.status)
	{
		case AC_OFF: statusStr = "OFF"; break;
		case AC_REPLAY: statusStr = "REPLAY"; break;
		case AC_LIVE: statusStr = "LIVE"; break;
		case AC_PAUSE: statusStr = "PAUSED"; break;
	}
	ImGui::Text("Status: %s", statusStr);

	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();

	// Current lap time
	ImGui::Text("Current Lap: %s", FormatLapTime(data.currentLapTime).c_str());
	ImGui::Text("Last Lap: %s", FormatLapTime(data.lastLapTime).c_str());
	ImGui::Text("Best Lap: %s", FormatLapTime(data.bestLapTime).c_str());
	ImGui::Text("Lap: %d", data.completedLaps);
}

void GUI::RenderLapHistory()
{
	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.4f, 0.8f, 1.0f, 1.0f));
	ImGui::Text("LAP HISTORY");
	ImGui::PopStyleColor();
	ImGui::Separator();
	ImGui::Spacing();

	std::vector<LapHistoryEntry> history;
	{
		std::lock_guard<std::mutex> lock(m_dataMutex);
		history = m_lapHistory;
	}

	if (history.empty())
	{
		ImGui::TextColored(ImVec4(0.5f, 0.5f, 0.5f, 1.0f), "No laps completed yet...");
		return;
	}

	// Table
	if (ImGui::BeginTable("LapTable", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg))
	{
		ImGui::TableSetupColumn("Lap", ImGuiTableColumnFlags_WidthFixed, 40);
		ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 60);
		ImGui::TableHeadersRow();

		// Show laps in reverse order (newest first)
		for (int i = (int)history.size() - 1; i >= 0; i--)
		{
			const auto& lap = history[i];
			ImGui::TableNextRow();

			// Lap number
			ImGui::TableSetColumnIndex(0);
			ImGui::Text("%d", lap.lapNumber);

			// Time
			ImGui::TableSetColumnIndex(1);
			if (lap.isBest)
			{
				ImGui::TextColored(ImVec4(0.8f, 0.2f, 1.0f, 1.0f), "%s", lap.lapTimeFormatted.c_str());
			}
			else
			{
				ImGui::Text("%s", lap.lapTimeFormatted.c_str());
			}

			// Status
			ImGui::TableSetColumnIndex(2);
			if (lap.isBest)
			{
				ImGui::TextColored(ImVec4(0.8f, 0.2f, 1.0f, 1.0f), "BEST");
			}
			else if (lap.isValid)
			{
				ImGui::TextColored(ImVec4(0.2f, 0.8f, 0.2f, 1.0f), "OK");
			}
			else
			{
				ImGui::TextColored(ImVec4(0.8f, 0.2f, 0.2f, 1.0f), "INV");
			}
		}

		ImGui::EndTable();
	}
}

void GUI::RenderConnectionStatus()
{
	bool wsConn, acConn;
	{
		std::lock_guard<std::mutex> lock(m_dataMutex);
		wsConn = m_wsConnected;
		acConn = m_acConnected;
	}

	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.8f, 0.8f, 0.8f, 1.0f));
	ImGui::Text("AC LAP SAVER");
	ImGui::PopStyleColor();

	ImGui::SameLine(m_width - 250.0f);

	// AC Status
	if (acConn)
		ImGui::TextColored(ImVec4(0.2f, 0.8f, 0.2f, 1.0f), "AC: Connected");
	else
		ImGui::TextColored(ImVec4(0.8f, 0.2f, 0.2f, 1.0f), "AC: Disconnected");

	ImGui::SameLine();

	// WebSocket Status
	if (wsConn)
		ImGui::TextColored(ImVec4(0.2f, 0.8f, 0.2f, 1.0f), "WS: Connected");
	else
		ImGui::TextColored(ImVec4(0.8f, 0.2f, 0.2f, 1.0f), "WS: Disconnected");
}

void GUI::RenderSettings()
{
	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.4f, 0.8f, 1.0f, 1.0f));
	ImGui::Text("WEBSOCKET SETTINGS");
	ImGui::PopStyleColor();
	ImGui::Separator();
	ImGui::Spacing();

	// Event name input
	ImGui::Text("Event Name:");
	ImGui::SameLine();
	
	// Disable input if WebSocket is enabled
	if (m_wsEnabled)
	{
		ImGui::BeginDisabled();
	}
	
	ImGui::PushItemWidth(200);
	ImGui::InputText("##EventName", m_eventName, sizeof(m_eventName));
	ImGui::PopItemWidth();
	
	if (m_wsEnabled)
	{
		ImGui::EndDisabled();
	}

	ImGui::Spacing();

	// WebSocket toggle switch
	bool canEnable = strlen(m_eventName) > 0;
	
	if (!canEnable && !m_wsEnabled)
	{
		ImGui::BeginDisabled();
	}

	bool wasEnabled = m_wsEnabled;
	if (ImGui::Checkbox("Enable WebSocket", &m_wsEnabled))
	{
		if (m_wsEnabled != wasEnabled && m_onWebSocketToggle)
		{
			m_onWebSocketToggle(m_wsEnabled, std::string(m_eventName));
		}
	}

	if (!canEnable && !m_wsEnabled)
	{
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.2f, 1.0f), "(Enter event name first)");
	}

	ImGui::Spacing();

	// Status
	bool wsConn;
	{
		std::lock_guard<std::mutex> lock(m_dataMutex);
		wsConn = m_wsConnected;
	}

	if (m_wsEnabled)
	{
		if (wsConn)
		{
			ImGui::TextColored(ImVec4(0.2f, 0.8f, 0.2f, 1.0f), "Status: Connected");
		}
		else
		{
			ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "Status: Connecting...");
		}
		ImGui::Text("Event: %s", m_eventName);
	}
	else
	{
		ImGui::TextColored(ImVec4(0.5f, 0.5f, 0.5f, 1.0f), "Status: Disabled");
	}
}

void GUI::RenderTrackMap()
{
	LapData data;
	{
		std::lock_guard<std::mutex> lock(m_dataMutex);
		data = m_currentLapData;
	}

	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.4f, 0.8f, 1.0f, 1.0f));
	ImGui::Text("TRACK MAP");
	ImGui::PopStyleColor();
	ImGui::Separator();
	ImGui::Spacing();

	// Check if track changed
	std::string trackName;
	if (!data.track.empty())
	{
		int size = WideCharToMultiByte(CP_UTF8, 0, data.track.c_str(), -1, nullptr, 0, nullptr, nullptr);
		trackName.resize(size);
		WideCharToMultiByte(CP_UTF8, 0, data.track.c_str(), -1, &trackName[0], size, nullptr, nullptr);
		// Remove null terminator if present
		if (!trackName.empty() && trackName.back() == '\0')
			trackName.pop_back();
	}

	// Load track if changed
	if (!trackName.empty() && trackName != m_currentTrack)
	{
		m_currentTrack = trackName;
		if (!m_trackMap->LoadTrack(trackName))
		{
			Logger::Info("[GUI]", "No track data for: " + trackName + ". Record a lap to create it.");
		}
	}

	// Recording controls
	if (m_isRecordingTrack)
	{
		ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "RECORDING...");
		ImGui::SameLine();
		if (ImGui::Button("Stop & Save"))
		{
			m_trackMap->StopRecording();
			m_trackMap->SaveTrack();
			m_isRecordingTrack = false;
		}
	}
	else
	{
		if (ImGui::Button("Record Track"))
		{
			if (!trackName.empty())
			{
				m_trackMap->StartRecording(trackName);
				m_isRecordingTrack = true;
			}
		}
		ImGui::SameLine();
		ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f), "(Drive 1 lap)");
	}

	ImGui::Spacing();

	// Draw track map
	ImVec2 canvasPos = ImGui::GetCursorScreenPos();
	ImVec2 canvasSize = ImGui::GetContentRegionAvail();
	
	// Minimum size
	if (canvasSize.x < 150) canvasSize.x = 150;
	if (canvasSize.y < 150) canvasSize.y = 150;

	ImDrawList* drawList = ImGui::GetWindowDrawList();
	
	// Background
	drawList->AddRectFilled(canvasPos, ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y), 
		IM_COL32(20, 20, 25, 255));
	drawList->AddRect(canvasPos, ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y), 
		IM_COL32(60, 60, 70, 255));

	// If recording, add current point
	if (m_isRecordingTrack && m_trackMap)
	{
		m_trackMap->AddPoint(data.carCoordinates[0], data.carCoordinates[2], data.normalizedCarPosition);
	}

	// Draw track
	if (m_trackMap && m_trackMap->HasTrackData())
	{
		std::vector<TrackPoint> points = m_trackMap->GetTrackPoints();
		
		if (points.size() >= 2)
		{
			float minX, maxX, minZ, maxZ;
			m_trackMap->GetBounds(minX, maxX, minZ, maxZ);
			
			float rangeX = maxX - minX;
			float rangeZ = maxZ - minZ;
			if (rangeX < 1.0f) rangeX = 1.0f;
			if (rangeZ < 1.0f) rangeZ = 1.0f;

			// Keep aspect ratio
			float scaleX = (canvasSize.x - 20) / rangeX;
			float scaleZ = (canvasSize.y - 20) / rangeZ;
			float scale = (std::min)(scaleX, scaleZ);

			float offsetX = canvasPos.x + 10 + (canvasSize.x - 20 - rangeX * scale) / 2;
			float offsetZ = canvasPos.y + 10 + (canvasSize.y - 20 - rangeZ * scale) / 2;

			// Draw track outline
			std::vector<ImVec2> trackLine;
			for (const auto& pt : points)
			{
				float screenX = offsetX + (pt.x - minX) * scale;
				float screenZ = offsetZ + (pt.z - minZ) * scale;
				trackLine.push_back(ImVec2(screenX, screenZ));
			}

			if (trackLine.size() >= 2)
			{
				// Draw track with thicker line
				drawList->AddPolyline(trackLine.data(), (int)trackLine.size(), 
					IM_COL32(100, 100, 120, 255), ImDrawFlags_None, 3.0f);
			}

			// Draw car position
			float carScreenX = offsetX + (data.carCoordinates[0] - minX) * scale;
			float carScreenZ = offsetZ + (data.carCoordinates[2] - minZ) * scale;
			
			// Car dot (red)
			drawList->AddCircleFilled(ImVec2(carScreenX, carScreenZ), 6.0f, IM_COL32(255, 50, 50, 255));
			drawList->AddCircle(ImVec2(carScreenX, carScreenZ), 6.0f, IM_COL32(255, 255, 255, 255), 0, 2.0f);
		}
	}
	else
	{
		// No track data - show message
		ImVec2 textPos = ImVec2(canvasPos.x + canvasSize.x / 2 - 60, canvasPos.y + canvasSize.y / 2 - 10);
		drawList->AddText(textPos, IM_COL32(150, 150, 150, 255), "No track data");
		textPos.y += 15;
		drawList->AddText(ImVec2(textPos.x - 20, textPos.y), IM_COL32(100, 100, 100, 255), "Click 'Record Track'");
	}

	// Reserve the canvas space
	ImGui::Dummy(canvasSize);
}

std::string GUI::FormatLapTime(int ms)
{
	if (ms <= 0) return "--:--.---";

	int minutes = ms / 60000;
	int seconds = (ms % 60000) / 1000;
	int millis = ms % 1000;

	char buffer[32];
	sprintf(buffer, "%02d:%02d.%03d", minutes, seconds, millis);
	return std::string(buffer);
}

bool GUI::CreateDeviceD3D(HWND hWnd)
{
	DXGI_SWAP_CHAIN_DESC sd = {};
	sd.BufferCount = 2;
	sd.BufferDesc.Width = 0;
	sd.BufferDesc.Height = 0;
	sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	sd.BufferDesc.RefreshRate.Numerator = 60;
	sd.BufferDesc.RefreshRate.Denominator = 1;
	sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.OutputWindow = hWnd;
	sd.SampleDesc.Count = 1;
	sd.SampleDesc.Quality = 0;
	sd.Windowed = TRUE;
	sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

	UINT createDeviceFlags = 0;
	D3D_FEATURE_LEVEL featureLevel;
	const D3D_FEATURE_LEVEL featureLevelArray[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
	
	HRESULT res = D3D11CreateDeviceAndSwapChain(
		nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createDeviceFlags,
		featureLevelArray, 2, D3D11_SDK_VERSION, &sd,
		&m_pSwapChain, &m_pd3dDevice, &featureLevel, &m_pd3dDeviceContext
	);

	if (res != S_OK)
		return false;

	CreateRenderTarget();
	return true;
}

void GUI::CleanupDeviceD3D()
{
	CleanupRenderTarget();
	if (m_pSwapChain) { m_pSwapChain->Release(); m_pSwapChain = nullptr; }
	if (m_pd3dDeviceContext) { m_pd3dDeviceContext->Release(); m_pd3dDeviceContext = nullptr; }
	if (m_pd3dDevice) { m_pd3dDevice->Release(); m_pd3dDevice = nullptr; }
}

void GUI::CreateRenderTarget()
{
	ID3D11Texture2D* pBackBuffer;
	m_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer));
	m_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &m_mainRenderTargetView);
	pBackBuffer->Release();
}

void GUI::CleanupRenderTarget()
{
	if (m_mainRenderTargetView) { m_mainRenderTargetView->Release(); m_mainRenderTargetView = nullptr; }
}

LRESULT WINAPI GUI::WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
		return true;

	switch (msg)
	{
	case WM_SIZE:
		if (g_guiInstance && g_guiInstance->m_pd3dDevice != nullptr && wParam != SIZE_MINIMIZED)
		{
			g_guiInstance->CleanupRenderTarget();
			g_guiInstance->m_pSwapChain->ResizeBuffers(0, (UINT)LOWORD(lParam), (UINT)HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
			g_guiInstance->m_width = LOWORD(lParam);
			g_guiInstance->m_height = HIWORD(lParam);
			g_guiInstance->CreateRenderTarget();
		}
		return 0;
	case WM_SYSCOMMAND:
		if ((wParam & 0xfff0) == SC_KEYMENU)
			return 0;
		break;
	case WM_DESTROY:
		if (g_guiInstance)
			g_guiInstance->m_running = false;
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(hWnd, msg, wParam, lParam);
}
