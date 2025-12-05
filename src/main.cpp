#include "stdafx.h"
#include <iostream>
#include <windows.h>
#include <TlHelp32.h>
#include <shellapi.h>
#include <algorithm>
#include "lap_tracker.h"
#include "websocket_broadcaster.h"
#include "ac_shared_memory.h"
#include "logger.h"
#include "gui.h"
#include "device_discovery.h"
#include "webhook_listener.h"
#include "button_clicker.h"
#include "config.h"

// Global pointers for signal handlers
LapTracker* g_lapTracker = nullptr;
WebSocketBroadcaster* g_broadcaster = nullptr;
ACSharedMemory* g_acReader = nullptr;
GUI* g_gui = nullptr;
DeviceDiscovery* g_discovery = nullptr;
WebhookListener* g_webhook = nullptr;
ButtonClicker* g_clicker = nullptr;
std::atomic<bool> g_running(true);
std::atomic<bool> g_serverDiscovered(false);
std::atomic<bool> g_wsEnabled(false);
std::string g_discoveredWsUrl = "";
std::string g_eventName = "";
std::string g_exePath = "";
AppConfig g_config;

// Console control handler
BOOL WINAPI ConsoleCtrlHandler(DWORD dwCtrlType)
{
	if (dwCtrlType == CTRL_C_EVENT || dwCtrlType == CTRL_BREAK_EVENT)
	{
		Logger::Warning("[MAIN]", "Ctrl+C detected, shutting down...");
		g_running = false;

		if (g_gui)
		{
			g_gui->Stop();
		}

		if (g_webhook)
		{
			g_webhook->Stop();
		}

		if (g_discovery)
		{
			g_discovery->StopScan();
		}

		if (g_broadcaster)
		{
			g_broadcaster->Stop();
		}

		if (g_lapTracker)
		{
			g_lapTracker->Stop();
		}

		return TRUE;
	}
	return FALSE;
}

// Callback for webhook click commands
void OnClickCommand(const std::string& code)
{
	Logger::Info("[MAIN]", "Received click command with code: " + code);
	
	if (g_clicker)
	{
		// Run in separate thread to not block webhook response
		std::thread clickThread([code]() {
			// Wait for LapTime to change (indicates new lap started)
			Logger::Info("[MAIN]", "Waiting for LapTime to change...");
			int lastLapTime = -1;
			
			// First, get the current LapTime
			if (g_acReader && g_acReader->IsConnected())
			{
				LapData lapData = g_acReader->ReadLapData();
				lastLapTime = lapData.currentLapTime;
				Logger::Info("[MAIN]", "Current LapTime: " + std::to_string(lastLapTime) + "ms");
			}
			
			// Now wait for it to change
			while (g_running)
			{
				if (g_acReader && g_acReader->IsConnected())
				{
					LapData lapData = g_acReader->ReadLapData();
					if (lapData.currentLapTime != lastLapTime)
					{
						Logger::Info("[MAIN]", "LapTime changed! " + std::to_string(lastLapTime) + "ms -> " + std::to_string(lapData.currentLapTime) + "ms");
						break;
					}
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
			}
			
			Logger::Info("[MAIN]", "Starting button search for code: " + code);
			bool success = g_clicker->FindAndClick();
			if (success)
			{
				Logger::Success("[MAIN]", "Button clicked successfully for code: " + code);
			}
			else
			{
				Logger::Warning("[MAIN]", "Button not found for code: " + code);
			}
		});
		clickThread.detach();
	}
}

// Callback for webhook kill commands - press ESC and close acs.exe
void OnKillCommand()
{
	Logger::Info("[MAIN]", "Received kill command - pressing ESC and terminating acs.exe");
	
	// Run in separate thread to not block webhook response
	std::thread killThread([]() {
		// Press ESC key
		Logger::Info("[MAIN]", "Pressing ESC key...");
		INPUT input = {0};
		input.type = INPUT_KEYBOARD;
		input.ki.wVk = VK_ESCAPE;
		
		// Key down
		SendInput(1, &input, sizeof(INPUT));
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
		
		// Key up
		input.ki.dwFlags = KEYEVENTF_KEYUP;
		SendInput(1, &input, sizeof(INPUT));
		
		Logger::Info("[MAIN]", "ESC key pressed, waiting 2 seconds...");
		
		// Wait 2 seconds
		std::this_thread::sleep_for(std::chrono::milliseconds(2000));
		
		// Find and terminate acs.exe process
		Logger::Info("[MAIN]", "Attempting to terminate acs.exe...");
		
		HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
		if (hSnapshot != INVALID_HANDLE_VALUE)
		{
			PROCESSENTRY32 pe32;
			pe32.dwSize = sizeof(PROCESSENTRY32);
			
			if (Process32First(hSnapshot, &pe32))
			{
				do
				{
					// Compare process name (case insensitive)
					std::wstring processName(pe32.szExeFile);
					std::transform(processName.begin(), processName.end(), processName.begin(), ::towlower);
					
					if (processName == L"acs.exe")
					{
						Logger::Info("[MAIN]", "Found acs.exe with PID: " + std::to_string(pe32.th32ProcessID));
						
						HANDLE hProcess = OpenProcess(PROCESS_TERMINATE, FALSE, pe32.th32ProcessID);
						if (hProcess != NULL)
						{
							if (TerminateProcess(hProcess, 0))
							{
								Logger::Success("[MAIN]", "acs.exe terminated successfully!");
							}
							else
							{
								Logger::Error("[MAIN]", "Failed to terminate acs.exe: " + std::to_string(GetLastError()));
							}
							CloseHandle(hProcess);
						}
						else
						{
							Logger::Error("[MAIN]", "Failed to open acs.exe process: " + std::to_string(GetLastError()));
						}
						break;
					}
				} while (Process32Next(hSnapshot, &pe32));
			}
			CloseHandle(hSnapshot);
		}
		else
		{
			Logger::Error("[MAIN]", "Failed to create process snapshot: " + std::to_string(GetLastError()));
		}
	});
	killThread.detach();
}

// Callback for webhook autopilot commands - click button, wait 2 seconds, press Ctrl+C
void OnAutopilotCommand()
{
	Logger::Info("[MAIN]", "Received autopilot command - clicking button and pressing Ctrl+C");
	
	// Run in separate thread to not block webhook response
	std::thread autopilotThread([]() {
		if (g_clicker)
		{
			Logger::Info("[MAIN]", "Looking for button...");
			bool success = g_clicker->FindAndClick();
			
			if (success)
			{
				Logger::Success("[MAIN]", "Button clicked, waiting 2 seconds...");
				std::this_thread::sleep_for(std::chrono::milliseconds(2000));
				
				// Press Ctrl+C
				Logger::Info("[MAIN]", "Pressing Ctrl+C...");
				
				INPUT inputs[4] = {};
				
				// Ctrl key down
				inputs[0].type = INPUT_KEYBOARD;
				inputs[0].ki.wVk = VK_CONTROL;
				
				// C key down
				inputs[1].type = INPUT_KEYBOARD;
				inputs[1].ki.wVk = 'C';
				
				// C key up
				inputs[2].type = INPUT_KEYBOARD;
				inputs[2].ki.wVk = 'C';
				inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;
				
				// Ctrl key up
				inputs[3].type = INPUT_KEYBOARD;
				inputs[3].ki.wVk = VK_CONTROL;
				inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;
				
				SendInput(4, inputs, sizeof(INPUT));
				
				// Move mouse to x:1000 y:0 after Ctrl+C
				Sleep(50);
				g_clicker->MoveTo(1000, 0);
				
				Logger::Success("[MAIN]", "Autopilot sequence completed!");
			}
			else
			{
				Logger::Warning("[MAIN]", "Button not found for autopilot");
			}
		}
		else
		{
			Logger::Warning("[MAIN]", "Button clicker not available");
		}
	});
	autopilotThread.detach();
}

// Callback for WebSocket toggle from GUI
void OnWebSocketToggle(bool enabled, const std::string& eventName)
{
	Logger::Info("[MAIN]", "WebSocket toggle: " + std::string(enabled ? "ENABLED" : "DISABLED") + ", Event: " + eventName);
	
	g_wsEnabled = enabled;
	g_eventName = eventName;
	
	// Save configuration to file
	g_config.wcStatus = enabled;
	g_config.eventName = eventName;
	SaveConfig(g_exePath, g_config);
	Logger::Info("[MAIN]", "Configuration saved to config.ini");
	
	if (enabled)
	{
		// Start WebSocket if not already running
		if (g_broadcaster == nullptr)
		{
			g_broadcaster = new WebSocketBroadcaster(g_discoveredWsUrl.empty() ? "ws://181.214.95.75:7080/input" : g_discoveredWsUrl, 1);
		}
		
		g_broadcaster->SetEventName(eventName);
		
		if (!g_broadcaster->IsRunning())
		{
			g_broadcaster->Start();
			Logger::Success("[MAIN]", "WebSocket Broadcaster started with event: " + eventName);
		}
	}
	else
	{
		// Stop WebSocket
		if (g_broadcaster && g_broadcaster->IsRunning())
		{
			g_broadcaster->Stop();
			Logger::Info("[MAIN]", "WebSocket Broadcaster stopped");
		}
	}
}

// Callback when a server is discovered
void OnServerDiscovered(const DiscoveredServer& server)
{
	Logger::Success("[DISCOVERY]", "Server discovered: " + server.name + " at " + server.ip + ":" + std::to_string(server.port));
	
	// Do handshake with the discovered server
	if (g_discovery)
	{
		DiscoveredServer updatedServer = server;
		if (g_discovery->DoHandshake(updatedServer))
		{
			Logger::Success("[DISCOVERY]", "Handshake successful! SimNum: " + std::to_string(updatedServer.simNum));
			Logger::Success("[DISCOVERY]", "WebSocket URL: " + updatedServer.wsUrl);
			
			g_discoveredWsUrl = updatedServer.wsUrl;
			g_serverDiscovered = true;
		}
		else
		{
			Logger::Error("[DISCOVERY]", "Handshake failed with server: " + server.ip);
		}
	}
}

// Discovery loop - keeps trying until a server is found
void DiscoveryLoop()
{
	Logger::Info("[DISCOVERY]", "Starting server discovery...");
	
	const int scanIntervalMs = 5000; // Scan every 5 seconds
	
	while (g_running && !g_serverDiscovered)
	{
		Logger::Info("[DISCOVERY]", "Scanning for servers...");
		
		if (g_discovery)
		{
			g_discovery->StartScan(OnServerDiscovered);
			
			// Wait for scan to complete (or timeout)
			std::this_thread::sleep_for(std::chrono::milliseconds(3000));
			g_discovery->StopScan();
		}
		
		if (!g_serverDiscovered)
		{
			Logger::Warning("[DISCOVERY]", "No server found, retrying in " + std::to_string(scanIntervalMs/1000) + " seconds...");
			std::this_thread::sleep_for(std::chrono::milliseconds(scanIntervalMs));
		}
	}
	
	if (g_serverDiscovered)
	{
		Logger::Success("[DISCOVERY]", "Server discovery completed!");
		Logger::Info("[DISCOVERY]", "WebSocket URL available: " + g_discoveredWsUrl);
		Logger::Info("[DISCOVERY]", "Enable WebSocket from GUI to start streaming");
	}
	
	Logger::Info("[DISCOVERY]", "Discovery loop stopped");
}

// Data sender loop - reads AC data and sends to WebSocket and GUI
void DataSenderLoop()
{
	Logger::Info("[SENDER]", "Data sender loop started");
	
	auto lastSendTime = std::chrono::steady_clock::now();
	auto lastReconnectTime = std::chrono::steady_clock::now();
	const int sendIntervalMs = 100; // Send every 100ms (10 times per second)
	const int reconnectIntervalMs = 3000; // Try to reconnect every 3 seconds

	while (g_running)
	{
		auto now = std::chrono::steady_clock::now();
		
		// Try to reconnect to AC if disconnected
		if (g_acReader && !g_acReader->IsConnected())
		{
			auto reconnectElapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastReconnectTime).count();
			if (reconnectElapsed >= reconnectIntervalMs)
			{
				Logger::Info("[SENDER]", "Attempting to connect to Assetto Corsa...");
				if (g_acReader->Connect())
				{
					Logger::Success("[SENDER]", "Connected to Assetto Corsa!");
				}
				lastReconnectTime = now;
			}
		}

		auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastSendTime).count();

		if (elapsed >= sendIntervalMs)
		{
			LapData lapData;
			bool acConnected = g_acReader && g_acReader->IsConnected();
			
			if (acConnected)
			{
				lapData = g_acReader->ReadLapData();
			}
			
			// Update GUI with latest data
			if (g_gui)
			{
				g_gui->UpdateLapData(lapData);
				g_gui->UpdateConnectionStatus(
					g_broadcaster ? g_broadcaster->IsRunning() : false,
					acConnected
				);
			}

			// Only send to WebSocket if enabled, connected, and we have valid data
			if (g_wsEnabled && g_broadcaster && g_broadcaster->IsRunning() && acConnected && (lapData.speedKmh > 0 || !lapData.playerName.empty()))
			{
				g_broadcaster->QueueData(lapData);
			}
			
			lastSendTime = now;
		}

		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}

	Logger::Info("[SENDER]", "Data sender loop stopped");
}

void OnLapDetected(const LapData& lapData)
{
	// This is called when a new lap is detected
	// Add lap to GUI history
	if (g_gui)
	{
		g_gui->AddLapToHistory(lapData.completedLaps, lapData.lastLapTime, true);
	}
}

void OnLapSaved(const LapRecord& lap)
{
	// This is called when a lap is saved to database
	Logger::Success("[LAP]", "Lap saved: " + lap.lapTimeFormatted);
}

// Check if a process is running by name
bool IsProcessRunning(const std::wstring& processName)
{
	HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (hSnapshot == INVALID_HANDLE_VALUE)
	{
		return false;
	}

	PROCESSENTRY32 pe32;
	pe32.dwSize = sizeof(PROCESSENTRY32);

	if (Process32First(hSnapshot, &pe32))
	{
		do
		{
			std::wstring currentProcess(pe32.szExeFile);
			std::transform(currentProcess.begin(), currentProcess.end(), currentProcess.begin(), ::towlower);
			
			std::wstring targetProcess = processName;
			std::transform(targetProcess.begin(), targetProcess.end(), targetProcess.begin(), ::towlower);

			if (currentProcess == targetProcess)
			{
				CloseHandle(hSnapshot);
				return true;
			}
		} while (Process32Next(hSnapshot, &pe32));
	}

	CloseHandle(hSnapshot);
	return false;
}

// Launch Assetto Corsa from Steam default path
bool LaunchAssettoCorsa()
{
	const wchar_t* acPath = L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\assettocorsa\\AssettoCorsa.exe";
	
	Logger::Info("[MAIN]", "Launching Assetto Corsa...");
	
	SHELLEXECUTEINFOW sei = { sizeof(sei) };
	sei.lpVerb = L"open";
	sei.lpFile = acPath;
	sei.nShow = SW_SHOWNORMAL;
	
	if (ShellExecuteExW(&sei))
	{
		Logger::Success("[MAIN]", "Assetto Corsa launched successfully!");
		return true;
	}
	else
	{
		DWORD err = GetLastError();
		Logger::Error("[MAIN]", "Failed to launch Assetto Corsa. Error: " + std::to_string(err));
		return false;
	}
}

int wmain(int argc, wchar_t* argv[])
{
	try
	{
		// Set console control handler first
		SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE);

		// Initialize logger
		Logger::Info("[MAIN]", "=====================================");
		Logger::Info("[MAIN]", "AC Lap Saver - Application Started");
		Logger::Info("[MAIN]", "=====================================");
		
		// Get executable path
		wchar_t exePathW[MAX_PATH];
		GetModuleFileNameW(nullptr, exePathW, MAX_PATH);
		
		// Convert to string
		char exePathA[MAX_PATH];
		WideCharToMultiByte(CP_UTF8, 0, exePathW, -1, exePathA, MAX_PATH, nullptr, nullptr);
		g_exePath = std::string(exePathA);
		Logger::Info("[CONFIG]", "Executable path: " + g_exePath);
		
		// Get config path
		size_t lastSlash = g_exePath.find_last_of("\\/");
		std::string configDir = (lastSlash != std::string::npos) ? g_exePath.substr(0, lastSlash + 1) : "";
		std::string configPath = configDir + "config.ini";
		Logger::Info("[CONFIG]", "Config path: " + configPath);
		
		// Load configuration from config.ini
		g_config = LoadConfig(g_exePath);
		Logger::Info("[CONFIG]", "Configuration loaded!");
		Logger::Info("[CONFIG]", "  WC_STATUS: " + std::string(g_config.wcStatus ? "ON" : "OFF"));
		Logger::Info("[CONFIG]", "  EVENT_NAME: '" + g_config.eventName + "'");

		// Check if Assetto Corsa is running
		Logger::Info("[MAIN]", "Checking if Assetto Corsa is running...");
		if (IsProcessRunning(L"AssettoCorsa.exe"))
		{
			Logger::Success("[MAIN]", "Assetto Corsa is already running!");
		}
		else
		{
			Logger::Warning("[MAIN]", "Assetto Corsa is not running. Launching...");
			if (!LaunchAssettoCorsa())
			{
				Logger::Error("[MAIN]", "Could not launch Assetto Corsa. Please start it manually.");
			}
			else
			{
				// Wait a bit for the game to start
				Logger::Info("[MAIN]", "Waiting for Assetto Corsa to initialize...");
				std::this_thread::sleep_for(std::chrono::seconds(5));
			}
		}

		// Create AC reader, tracker and GUI
		g_acReader = new ACSharedMemory();
		g_lapTracker = new LapTracker();
		g_gui = new GUI();
		g_discovery = new DeviceDiscovery();
		g_webhook = new WebhookListener(5001);
		g_clicker = new ButtonClicker();

		// Load button image for clicker
		std::string buttonImagePath = "button.png";
		// Try BMP format as fallback
		if (!g_clicker->LoadButtonImage(buttonImagePath))
		{
			buttonImagePath = "button.bmp";
			if (!g_clicker->LoadButtonImage(buttonImagePath))
			{
				Logger::Warning("[MAIN]", "Button image not found (button.png or button.bmp). Click feature disabled.");
			}
		}

		// Set webhook callbacks
		g_webhook->SetClickCallback(OnClickCommand);
		g_webhook->SetKillCallback(OnKillCommand);
		g_webhook->SetAutopilotCallback(OnAutopilotCommand);

		// Start webhook listener
		Logger::Info("[MAIN]", "Starting Webhook Listener on port 5001...");
		if (!g_webhook->Start())
		{
			Logger::Warning("[MAIN]", "Failed to start webhook listener");
		}

		// Set callbacks
		g_lapTracker->m_onLapDetected = OnLapDetected;
		g_lapTracker->m_onLapSaved = OnLapSaved;

		// Try initial connection to AC shared memory (don't fail if not connected)
		Logger::Info("[MAIN]", "Attempting to connect to AC shared memory...");
		if (g_acReader->Connect())
		{
			Logger::Success("[MAIN]", "Connected to Assetto Corsa!");
			
			// Initialize LapTracker only if AC is connected
			Logger::Info("[MAIN]", "Initializing LapTracker...");
			if (!g_lapTracker->Initialize())
			{
				Logger::Warning("[MAIN]", "LapTracker initialization had issues, continuing anyway...");
			}
			g_lapTracker->Start();
		}
		else
		{
			Logger::Warning("[MAIN]", "Assetto Corsa not running. Will keep trying to connect...");
		}

		// Initialize GUI
		Logger::Info("[MAIN]", "Initializing GUI...");
		
		// Apply loaded config to GUI before initialization
		g_gui->SetInitialEventName(g_config.eventName);
		g_gui->SetInitialWsEnabled(g_config.wcStatus);
		
		if (!g_gui->Initialize(900, 700))
		{
			Logger::Error("[MAIN]", "Failed to initialize GUI");
			// Continue without GUI
		}
		
		// Set WebSocket toggle callback
		g_gui->SetWebSocketToggleCallback(OnWebSocketToggle);
		
		// If WC_STATUS was ON in config, trigger the WebSocket connection
		if (g_config.wcStatus)
		{
			Logger::Info("[MAIN]", "Auto-enabling WebSocket from config...");
			OnWebSocketToggle(true, g_config.eventName);
		}

		// Start discovery thread (will start WebSocket when server is found)
		Logger::Info("[MAIN]", "Starting Device Discovery...");
		std::thread discoveryThread(DiscoveryLoop);

		// Start data sender thread
		Logger::Info("[MAIN]", "Starting Data Sender...");
		std::thread senderThread(DataSenderLoop);

		Logger::Success("[MAIN]", "Application initialized and running");
		Logger::Info("[MAIN]", "");

		// Run GUI on main thread (blocks until window is closed)
		g_gui->Run();

		// Stop running flag when GUI closes
		g_running = false;

		// Wait for threads
		if (discoveryThread.joinable())
		{
			discoveryThread.join();
		}
		
		if (senderThread.joinable())
		{
			senderThread.join();
		}

		// Cleanup
		Logger::Info("[MAIN]", "Cleaning up...");

		if (g_webhook)
		{
			g_webhook->Stop();
			delete g_webhook;
		}

		if (g_clicker)
		{
			delete g_clicker;
		}

		if (g_discovery)
		{
			g_discovery->StopScan();
			delete g_discovery;
		}

		if (g_broadcaster)
		{
			g_broadcaster->Stop();
			delete g_broadcaster;
		}

		if (g_lapTracker)
		{
			g_lapTracker->Stop();
			delete g_lapTracker;
		}

		if (g_acReader)
		{
			g_acReader->Disconnect();
			delete g_acReader;
		}

		if (g_gui)
		{
			delete g_gui;
		}

		Logger::Info("[MAIN]", "=====================================");
		Logger::Info("[MAIN]", "AC Lap Saver - Application Closed");
		Logger::Info("[MAIN]", "=====================================");

		return 0;
	}
	catch (const std::exception& e)
	{
		Logger::Error("[MAIN]", std::string("Unhandled exception: ") + e.what());
		g_running = false;

		if (g_gui)
		{
			g_gui->Stop();
			delete g_gui;
		}

		if (g_webhook)
		{
			g_webhook->Stop();
			delete g_webhook;
		}

		if (g_clicker)
		{
			delete g_clicker;
		}

		if (g_discovery)
		{
			g_discovery->StopScan();
			delete g_discovery;
		}

		if (g_broadcaster)
		{
			g_broadcaster->Stop();
			delete g_broadcaster;
		}

		if (g_lapTracker)
		{
			g_lapTracker->Stop();
			delete g_lapTracker;
		}

		if (g_acReader)
		{
			g_acReader->Disconnect();
			delete g_acReader;
		}

		return 1;
	}
}
