#include "stdafx.h"
#include "device_discovery.h"
#include "logger.h"
#include <sstream>
#include <algorithm>

DeviceDiscovery::DeviceDiscovery(DiscoveryCallback callback)
	: m_callback(callback), m_isDiscovering(false), m_wsaInitialized(false)
{
	// Initialize WinSock
	WSADATA wsaData;
	int result = WSAStartup(MAKEWORD(2, 2), &wsaData);
	if (result != 0)
	{
		Logger::Error("[DISCOVERY]", "WSAStartup failed with error: " + std::to_string(result));
	}
	else
	{
		m_wsaInitialized = true;
		Logger::Info("[DISCOVERY]", "WinSock initialized successfully");
	}
}

DeviceDiscovery::~DeviceDiscovery()
{
	StopDiscovery();
	
	if (m_wsaInitialized)
	{
		WSACleanup();
	}
}

std::string DeviceDiscovery::GetLocalIP()
{
	std::string localIP;

	// Create a UDP socket to determine local IP
	SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (sock == INVALID_SOCKET)
	{
		Logger::Error("[DISCOVERY]", "Failed to create socket for local IP detection");
		return "";
	}

	// Connect to Google DNS (doesn't actually send data)
	sockaddr_in addr;
	addr.sin_family = AF_INET;
	addr.sin_port = htons(80);
	inet_pton(AF_INET, "8.8.8.8", &addr.sin_addr);

	if (connect(sock, (sockaddr*)&addr, sizeof(addr)) == 0)
	{
		sockaddr_in localAddr;
		int addrLen = sizeof(localAddr);
		if (getsockname(sock, (sockaddr*)&localAddr, &addrLen) == 0)
		{
			char ipStr[INET_ADDRSTRLEN];
			inet_ntop(AF_INET, &localAddr.sin_addr, ipStr, INET_ADDRSTRLEN);
			localIP = ipStr;
		}
	}

	closesocket(sock);

	if (localIP.empty())
	{
		// Fallback: use hostname
		char hostname[256];
		if (gethostname(hostname, sizeof(hostname)) == 0)
		{
			struct addrinfo hints, *result;
			memset(&hints, 0, sizeof(hints));
			hints.ai_family = AF_INET;
			hints.ai_socktype = SOCK_STREAM;

			if (getaddrinfo(hostname, nullptr, &hints, &result) == 0)
			{
				sockaddr_in* addr = (sockaddr_in*)result->ai_addr;
				char ipStr[INET_ADDRSTRLEN];
				inet_ntop(AF_INET, &addr->sin_addr, ipStr, INET_ADDRSTRLEN);
				localIP = ipStr;
				freeaddrinfo(result);
			}
		}
	}

	return localIP;
}

std::string DeviceDiscovery::GetLocalSubnet()
{
	std::string localIP = GetLocalIP();
	if (localIP.empty())
	{
		return "";
	}

	// Extract first 3 octets
	size_t lastDot = localIP.rfind('.');
	if (lastDot == std::string::npos)
	{
		return "";
	}

	std::string subnet = localIP.substr(0, lastDot);
	Logger::Info("[DISCOVERY]", "Local IP: " + localIP + ", Subnet: " + subnet + ".0/24");
	return subnet;
}

std::string DeviceDiscovery::HttpPost(const std::string& ip, int port, const std::string& path, int timeoutMs)
{
	SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (sock == INVALID_SOCKET)
	{
		return "";
	}

	// Set timeout
	DWORD timeout = timeoutMs;
	setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof(timeout));
	setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (const char*)&timeout, sizeof(timeout));

	// Set non-blocking for connect with timeout
	u_long mode = 1;
	ioctlsocket(sock, FIONBIO, &mode);

	sockaddr_in addr;
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	inet_pton(AF_INET, ip.c_str(), &addr.sin_addr);

	// Start connection
	connect(sock, (sockaddr*)&addr, sizeof(addr));

	// Wait for connection with timeout using select
	fd_set writeSet;
	FD_ZERO(&writeSet);
	FD_SET(sock, &writeSet);

	timeval tv;
	tv.tv_sec = timeoutMs / 1000;
	tv.tv_usec = (timeoutMs % 1000) * 1000;

	int selectResult = select(0, nullptr, &writeSet, nullptr, &tv);
	if (selectResult <= 0)
	{
		closesocket(sock);
		return "";
	}

	// Check for connection errors
	int error = 0;
	int errorLen = sizeof(error);
	getsockopt(sock, SOL_SOCKET, SO_ERROR, (char*)&error, &errorLen);
	if (error != 0)
	{
		closesocket(sock);
		return "";
	}

	// Set back to blocking
	mode = 0;
	ioctlsocket(sock, FIONBIO, &mode);

	// Build HTTP POST request with JSON body
	std::string jsonBody = "{\"simNum\": 1}";
	
	std::ostringstream request;
	request << "POST " << path << " HTTP/1.1\r\n"
			<< "Host: " << ip << ":" << port << "\r\n"
			<< "Content-Type: application/json\r\n"
			<< "Content-Length: " << jsonBody.length() << "\r\n"
			<< "Connection: close\r\n"
			<< "\r\n"
			<< jsonBody;

	std::string reqStr = request.str();
	if (send(sock, reqStr.c_str(), (int)reqStr.length(), 0) == SOCKET_ERROR)
	{
		closesocket(sock);
		return "";
	}

	// Receive response
	std::string response;
	char buffer[4096];
	int received;

	while ((received = recv(sock, buffer, sizeof(buffer) - 1, 0)) > 0)
	{
		buffer[received] = '\0';
		response += buffer;
	}

	closesocket(sock);

	// Extract body from HTTP response
	size_t bodyStart = response.find("\r\n\r\n");
	if (bodyStart != std::string::npos)
	{
		return response.substr(bodyStart + 4);
	}

	return response;
}

bool DeviceDiscovery::ParseJsonSuccess(const std::string& json, DiscoveredServer& outDevice)
{
	// Simple JSON parsing for {"success": true, "simNum": N, "wsUrl": "..."}
	
	// Check for "success": true or "success":true
	if (json.find("\"success\"") == std::string::npos)
	{
		return false;
	}

	// Find success value
	size_t successPos = json.find("\"success\"");
	if (successPos == std::string::npos)
	{
		return false;
	}

	// Look for true after success
	size_t truePos = json.find("true", successPos);
	size_t falsePos = json.find("false", successPos);

	if (truePos == std::string::npos || (falsePos != std::string::npos && falsePos < truePos))
	{
		return false;
	}

	outDevice.success = true;

	// Try to extract simNum
	size_t simNumPos = json.find("\"simNum\"");
	if (simNumPos != std::string::npos)
	{
		size_t colonPos = json.find(':', simNumPos);
		if (colonPos != std::string::npos)
		{
			size_t numStart = colonPos + 1;
			while (numStart < json.length() && (json[numStart] == ' ' || json[numStart] == '\t'))
			{
				numStart++;
			}

			std::string numStr;
			while (numStart < json.length() && json[numStart] >= '0' && json[numStart] <= '9')
			{
				numStr += json[numStart++];
			}

			if (!numStr.empty())
			{
				outDevice.simNum = std::stoi(numStr);
			}
		}
	}

	// Try to extract wsUrl
	size_t wsUrlPos = json.find("\"wsUrl\"");
	if (wsUrlPos != std::string::npos)
	{
		size_t colonPos = json.find(':', wsUrlPos);
		if (colonPos != std::string::npos)
		{
			size_t quoteStart = json.find('"', colonPos + 1);
			if (quoteStart != std::string::npos)
			{
				size_t quoteEnd = json.find('"', quoteStart + 1);
				if (quoteEnd != std::string::npos)
				{
					outDevice.wsUrl = json.substr(quoteStart + 1, quoteEnd - quoteStart - 1);
				}
			}
		}
	}

	// Try to extract name
	size_t namePos = json.find("\"name\"");
	if (namePos != std::string::npos)
	{
		size_t colonPos = json.find(':', namePos);
		if (colonPos != std::string::npos)
		{
			size_t quoteStart = json.find('"', colonPos + 1);
			if (quoteStart != std::string::npos)
			{
				size_t quoteEnd = json.find('"', quoteStart + 1);
				if (quoteEnd != std::string::npos)
				{
					outDevice.name = json.substr(quoteStart + 1, quoteEnd - quoteStart - 1);
				}
			}
		}
	}

	return true;
}

bool DeviceDiscovery::TryHandshake(const std::string& ip, DiscoveredServer& outDevice)
{
	std::string response = HttpPost(ip, HANDSHAKE_PORT, HANDSHAKE_ENDPOINT, HANDSHAKE_TIMEOUT_MS);

	if (response.empty())
	{
		return false;
	}

	if (ParseJsonSuccess(response, outDevice))
	{
		outDevice.ip = ip;
		outDevice.port = HANDSHAKE_PORT;
		
		// WebSocket URL is always the fixed remote server
		outDevice.wsUrl = "ws://181.214.95.75:7080/input";
		Logger::Info("[DISCOVERY]", "Using fixed WebSocket URL: " + outDevice.wsUrl);

		return true;
	}

	return false;
}

bool DeviceDiscovery::DoHandshake(DiscoveredServer& server)
{
	std::string response = HttpPost(server.ip, HANDSHAKE_PORT, HANDSHAKE_ENDPOINT, HANDSHAKE_TIMEOUT_MS);

	if (response.empty())
	{
		return false;
	}

	if (ParseJsonSuccess(response, server))
	{
		// WebSocket URL is always the fixed remote server
		server.wsUrl = "ws://181.214.95.75:7080/input";
		Logger::Info("[DISCOVERY]", "Handshake successful, SimNum: " + std::to_string(server.simNum));
		return server.success;
	}

	return false;
}

void DeviceDiscovery::DiscoveryWorker(int startIP, int endIP, const std::string& subnet)
{
	for (int i = startIP; i <= endIP && m_isDiscovering; i++)
	{
		std::string ip = subnet + "." + std::to_string(i);

		DiscoveredServer device;
		if (TryHandshake(ip, device))
		{
			{
				std::lock_guard<std::mutex> lock(m_devicesMutex);
				
				// Check if already discovered
				bool alreadyFound = false;
				for (const auto& d : m_discoveredDevices)
				{
					if (d.ip == device.ip)
					{
						alreadyFound = true;
						break;
					}
				}

				if (!alreadyFound)
				{
					m_discoveredDevices.push_back(device);

					std::ostringstream msg;
					msg << "Device discovered at " << device.ip << ":" << device.port;
					if (device.simNum > 0)
					{
						msg << " (SimNum: " << device.simNum << ")";
					}
					Logger::Success("[DISCOVERY]", msg.str());

					// Call callback
					if (m_callback)
					{
						m_callback(device);
					}
				}
			}
		}

		// Small delay to avoid network congestion
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
}

void DeviceDiscovery::DiscoveryThreadMain()
{
	std::string subnet = GetLocalSubnet();
	if (subnet.empty())
	{
		Logger::Error("[DISCOVERY]", "Failed to get local subnet");
		m_isDiscovering = false;
		return;
	}

	Logger::Info("[DISCOVERY]", "Starting device discovery on subnet " + subnet + ".0/24...");

	// Create worker threads
	std::vector<std::thread> workers;
	int ipsPerThread = 254 / MAX_THREADS;

	for (int t = 0; t < MAX_THREADS && m_isDiscovering; t++)
	{
		int startIP = t * ipsPerThread + 1;
		int endIP = (t == MAX_THREADS - 1) ? 254 : (t + 1) * ipsPerThread;

		workers.emplace_back(&DeviceDiscovery::DiscoveryWorker, this, startIP, endIP, subnet);
	}

	// Wait for all workers
	for (auto& worker : workers)
	{
		if (worker.joinable())
		{
			worker.join();
		}
	}

	std::ostringstream msg;
	msg << "Device discovery complete. Found " << m_discoveredDevices.size() << " device(s)";
	Logger::Info("[DISCOVERY]", msg.str());

	m_isDiscovering = false;
}

std::vector<DiscoveredServer> DeviceDiscovery::DiscoverDevices()
{
	m_isDiscovering = true;
	m_discoveredDevices.clear();

	DiscoveryThreadMain();

	return m_discoveredDevices;
}

void DeviceDiscovery::StartScan(DiscoveryCallback callback)
{
	if (m_isDiscovering)
	{
		Logger::Warning("[DISCOVERY]", "Discovery already in progress");
		return;
	}

	m_callback = callback;
	m_isDiscovering = true;
	m_discoveredDevices.clear();

	m_discoveryThread = std::thread(&DeviceDiscovery::DiscoveryThreadMain, this);
	m_discoveryThread.detach();

	Logger::Info("[DISCOVERY]", "Background discovery started");
}

void DeviceDiscovery::StopScan()
{
	m_isDiscovering = false;
}

void DeviceDiscovery::StartDiscoveryBackground()
{
	StartScan(m_callback);
}

void DeviceDiscovery::StopDiscovery()
{
	StopScan();
}

std::vector<DiscoveredServer> DeviceDiscovery::GetServers()
{
	std::lock_guard<std::mutex> lock(m_devicesMutex);
	return m_discoveredDevices;
}

std::vector<DiscoveredServer> DeviceDiscovery::GetDiscoveredDevices()
{
	return GetServers();
}

DiscoveredServer DeviceDiscovery::GetFirstDevice()
{
	std::lock_guard<std::mutex> lock(m_devicesMutex);
	if (!m_discoveredDevices.empty())
	{
		return m_discoveredDevices[0];
	}
	return DiscoveredServer();
}
