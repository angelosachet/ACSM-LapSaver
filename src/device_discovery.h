#pragma once

#include <string>
#include <vector>
#include <thread>
#include <atomic>
#include <mutex>
#include <functional>

struct DiscoveredServer
{
	std::string ip;
	int port;
	bool success;
	std::string wsUrl;
	int simNum;
	std::string name;

	DiscoveredServer() : port(0), success(false), simNum(0) {}
};

// Alias for backward compatibility
typedef DiscoveredServer DeviceInfo;

class DeviceDiscovery
{
public:
	// Callback type for when a device is discovered
	typedef std::function<void(const DiscoveredServer&)> DiscoveryCallback;

	DeviceDiscovery(DiscoveryCallback callback = nullptr);
	~DeviceDiscovery();

	// Get local subnet (e.g., "192.168.0")
	std::string GetLocalSubnet();

	// Get local IP address
	std::string GetLocalIP();

	// Try handshake with a specific IP
	bool TryHandshake(const std::string& ip, DiscoveredServer& outDevice);

	// Discover all devices on local subnet (blocking)
	std::vector<DiscoveredServer> DiscoverDevices();

	// Start discovery loop (keeps trying until stopped)
	void StartScan(DiscoveryCallback callback);

	// Stop discovery
	void StopScan();

	// Start discovery in background thread (single pass)
	void StartDiscoveryBackground();

	// Stop discovery
	void StopDiscovery();

	// Check if discovery is in progress
	bool IsDiscovering() const { return m_isDiscovering; }

	// Get discovered devices
	std::vector<DiscoveredServer> GetServers();
	std::vector<DiscoveredServer> GetDiscoveredDevices();

	// Get the first discovered device (for WebSocket connection)
	DiscoveredServer GetFirstDevice();

	// Check if any device was found
	bool HasDevice() const { return !m_discoveredDevices.empty(); }

	// Perform handshake with a discovered server
	bool DoHandshake(DiscoveredServer& server);

private:
	void DiscoveryWorker(int startIP, int endIP, const std::string& subnet);
	void DiscoveryThreadMain();
	std::string HttpPost(const std::string& ip, int port, const std::string& path, int timeoutMs);
	bool ParseJsonSuccess(const std::string& json, DiscoveredServer& outDevice);

	DiscoveryCallback m_callback;
	std::vector<DiscoveredServer> m_discoveredDevices;
	std::mutex m_devicesMutex;
	std::atomic<bool> m_isDiscovering;
	std::thread m_discoveryThread;
	bool m_wsaInitialized;

	// Configuration
	static const int HANDSHAKE_PORT = 3000;
	static const int HANDSHAKE_TIMEOUT_MS = 2000;
	static const int MAX_THREADS = 20;
	const std::string HANDSHAKE_ENDPOINT = "/simulators/handshake/register";
};
