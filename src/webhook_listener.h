#pragma once

#include <string>
#include <thread>
#include <atomic>
#include <functional>

// Callback type for when a click command is received
typedef std::function<void(const std::string& code)> ClickCommandCallback;

// Callback type for when a kill command is received
typedef std::function<void()> KillCommandCallback;

// Callback type for when an autopilot command is received
typedef std::function<void()> AutopilotCommandCallback;

class WebhookListener
{
public:
	WebhookListener(int port = 5001);
	~WebhookListener();

	// Set callback for click commands
	void SetClickCallback(ClickCommandCallback callback) { m_clickCallback = callback; }

	// Set callback for kill commands
	void SetKillCallback(KillCommandCallback callback) { m_killCallback = callback; }

	// Set callback for autopilot commands
	void SetAutopilotCallback(AutopilotCommandCallback callback) { m_autopilotCallback = callback; }

	// Start listening for HTTP requests
	bool Start();

	// Stop the listener
	void Stop();

	// Check if running
	bool IsRunning() const { return m_running; }

private:
	void ListenerThread();
	void HandleClient(SOCKET clientSocket);
	std::string ParseJsonCode(const std::string& body);
	void SendResponse(SOCKET clientSocket, int statusCode, const std::string& body);

	int m_port;
	SOCKET m_serverSocket;
	std::thread m_listenerThread;
	std::atomic<bool> m_running;
	bool m_wsaInitialized;
	ClickCommandCallback m_clickCallback;
	KillCommandCallback m_killCallback;
	AutopilotCommandCallback m_autopilotCallback;
};
