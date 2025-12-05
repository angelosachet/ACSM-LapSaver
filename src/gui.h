#pragma once

#include <string>
#include <vector>
#include <atomic>
#include <functional>
#include "ac_shared_memory.h"
#include "websocket_broadcaster.h"
#include "track_map.h"

struct LapHistoryEntry
{
	int lapNumber;
	int lapTimeMs;
	std::string lapTimeFormatted;
	bool isValid;
	bool isBest;
};

class GUI
{
public:
	GUI();
	~GUI();

	bool Initialize(int width = 800, int height = 600);
	void Run();
	void Stop();

	// Data setters (called from other threads)
	void UpdateLapData(const LapData& data);
	void UpdateConnectionStatus(bool wsConnected, bool acConnected);
	void AddLapToHistory(int lapNumber, int lapTimeMs, bool isValid);
	void SetBroadcaster(WebSocketBroadcaster* broadcaster);
	void SetWebSocketToggleCallback(std::function<void(bool, const std::string&)> callback);
	std::string GetEventName() const;
	
	// Config setters (call before Initialize)
	void SetInitialWsEnabled(bool enabled);
	void SetInitialEventName(const std::string& name);
	bool IsWsEnabled() const;

private:
	// Window
	HWND m_hwnd;
	int m_width;
	int m_height;
	std::atomic<bool> m_running;

	// DirectX 11
	ID3D11Device* m_pd3dDevice;
	ID3D11DeviceContext* m_pd3dDeviceContext;
	IDXGISwapChain* m_pSwapChain;
	ID3D11RenderTargetView* m_mainRenderTargetView;

	// Data (thread-safe access)
	std::mutex m_dataMutex;
	LapData m_currentLapData;
	bool m_wsConnected;
	bool m_acConnected;
	std::vector<LapHistoryEntry> m_lapHistory;
	int m_bestLapTimeMs;
	WebSocketBroadcaster* m_broadcaster;

	// WebSocket control
	bool m_wsEnabled;
	char m_eventName[128];
	std::function<void(bool, const std::string&)> m_onWebSocketToggle;

	// Track map
	TrackMap* m_trackMap;
	std::string m_currentTrack;
	bool m_isRecordingTrack;

	// ImGui rendering
	void RenderFrame();
	void RenderDashboard();
	void RenderLapHistory();
	void RenderConnectionStatus();
	void RenderSettings();
	void RenderTrackMap();

	// DirectX helpers
	bool CreateDeviceD3D(HWND hWnd);
	void CleanupDeviceD3D();
	void CreateRenderTarget();
	void CleanupRenderTarget();

	// Window helpers
	static LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

	// Utility
	std::string FormatLapTime(int ms);
};
