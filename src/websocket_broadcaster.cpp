#include "stdafx.h"
#include "websocket_broadcaster.h"
#include "logger.h"
#include <thread>
#include <chrono>
#include <sstream>
#include <iomanip>
#include <random>
#include <cstring>

// SimpleJSON implementation
std::string SimpleJSON::dump() const
{
	std::ostringstream oss;
	oss << "{";

	bool first = true;
	for (const auto& kv : m_values)
	{
		if (!first) oss << ",";
		oss << "\"" << kv.first << "\":";
		if (kv.second[0] == '"' || (kv.second[0] >= '0' && kv.second[0] <= '9') || kv.second == "true" || kv.second == "false")
		{
			oss << kv.second;
		}
		else
		{
			oss << "\"" << kv.second << "\"";
		}
		first = false;
	}

	for (const auto& kv : m_objects)
	{
		if (!first) oss << ",";
		oss << "\"" << kv.first << "\":" << kv.second.dump();
		first = false;
	}

	for (const auto& kv : m_arrays)
	{
		if (!first) oss << ",";
		oss << "\"" << kv.first << "\":[";
		bool firstArr = true;
		for (int val : kv.second)
		{
			if (!firstArr) oss << ",";
			oss << val;
			firstArr = false;
		}
		oss << "]";
		first = false;
	}

	oss << "}";
	return oss.str();
}

void SimpleJSON::set(const std::string& key, const std::string& value)
{
	m_values[key] = "\"" + value + "\"";
}

void SimpleJSON::setInt(const std::string& key, int value)
{
	m_values[key] = std::to_string(value);
}

void SimpleJSON::setFloat(const std::string& key, float value)
{
	std::ostringstream oss;
	oss << std::fixed << std::setprecision(1) << value;
	m_values[key] = oss.str();
}

void SimpleJSON::setArray(const std::string& key, const std::vector<int>& values)
{
	m_arrays[key] = values;
}

void SimpleJSON::setObject(const std::string& key, const SimpleJSON& obj)
{
	m_objects[key] = obj;
}

// Base64 encoding for WebSocket key
static const char base64_chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string base64_encode(const unsigned char* data, size_t len)
{
	std::string ret;
	int i = 0;
	unsigned char char_array_3[3];
	unsigned char char_array_4[4];

	while (len--)
	{
		char_array_3[i++] = *(data++);
		if (i == 3)
		{
			char_array_4[0] = (char_array_3[0] & 0xfc) >> 2;
			char_array_4[1] = ((char_array_3[0] & 0x03) << 4) + ((char_array_3[1] & 0xf0) >> 4);
			char_array_4[2] = ((char_array_3[1] & 0x0f) << 2) + ((char_array_3[2] & 0xc0) >> 6);
			char_array_4[3] = char_array_3[2] & 0x3f;

			for (i = 0; i < 4; i++)
				ret += base64_chars[char_array_4[i]];
			i = 0;
		}
	}

	if (i)
	{
		for (int j = i; j < 3; j++)
			char_array_3[j] = '\0';

		char_array_4[0] = (char_array_3[0] & 0xfc) >> 2;
		char_array_4[1] = ((char_array_3[0] & 0x03) << 4) + ((char_array_3[1] & 0xf0) >> 4);
		char_array_4[2] = ((char_array_3[1] & 0x0f) << 2) + ((char_array_3[2] & 0xc0) >> 6);

		for (int j = 0; j < i + 1; j++)
			ret += base64_chars[char_array_4[j]];

		while (i++ < 3)
			ret += '=';
	}

	return ret;
}

// WebSocketBroadcaster implementation
WebSocketBroadcaster::WebSocketBroadcaster(const std::string& serverUrl, int simId)
	: m_serverUrl(serverUrl), m_simId(simId), m_running(false), m_reconnectAttempts(0),
	  m_socket(INVALID_SOCKET), m_connected(false), m_port(80)
{
	// Initialize Winsock
	WSADATA wsaData;
	if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0)
	{
		Logger::Error("[WEBSOCKET]", "WSAStartup failed");
	}

	ParseUrl(serverUrl);
}

WebSocketBroadcaster::~WebSocketBroadcaster()
{
	Stop();
	Disconnect();
	WSACleanup();
}

void WebSocketBroadcaster::ParseUrl(const std::string& url)
{
	// Parse ws://host:port/path
	std::string temp = url;
	
	// Remove ws:// or wss://
	if (temp.substr(0, 5) == "ws://")
		temp = temp.substr(5);
	else if (temp.substr(0, 6) == "wss://")
		temp = temp.substr(6);

	// Find path
	size_t pathPos = temp.find('/');
	if (pathPos != std::string::npos)
	{
		m_path = temp.substr(pathPos);
		temp = temp.substr(0, pathPos);
	}
	else
	{
		m_path = "/";
	}

	// Find port
	size_t portPos = temp.find(':');
	if (portPos != std::string::npos)
	{
		m_host = temp.substr(0, portPos);
		m_port = std::stoi(temp.substr(portPos + 1));
	}
	else
	{
		m_host = temp;
		m_port = 80;
	}

	std::ostringstream msg;
	msg << "Parsed URL - Host: " << m_host << ", Port: " << m_port << ", Path: " << m_path;
	Logger::Info("[WEBSOCKET]", msg.str());
}

bool WebSocketBroadcaster::Connect()
{
	std::lock_guard<std::mutex> lock(m_socketMutex);

	if (m_connected)
		return true;

	// Create socket
	m_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (m_socket == INVALID_SOCKET)
	{
		Logger::Error("[WEBSOCKET]", "Failed to create socket");
		return false;
	}

	// Resolve hostname
	struct addrinfo hints, *result = nullptr;
	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_protocol = IPPROTO_TCP;

	std::string portStr = std::to_string(m_port);
	if (getaddrinfo(m_host.c_str(), portStr.c_str(), &hints, &result) != 0)
	{
		Logger::Error("[WEBSOCKET]", "Failed to resolve hostname: " + m_host);
		closesocket(m_socket);
		m_socket = INVALID_SOCKET;
		return false;
	}

	// Connect
	if (connect(m_socket, result->ai_addr, (int)result->ai_addrlen) == SOCKET_ERROR)
	{
		std::ostringstream msg;
		msg << "Failed to connect to " << m_host << ":" << m_port;
		Logger::Error("[WEBSOCKET]", msg.str());
		freeaddrinfo(result);
		closesocket(m_socket);
		m_socket = INVALID_SOCKET;
		return false;
	}

	freeaddrinfo(result);

	// Generate WebSocket key
	std::random_device rd;
	std::mt19937 gen(rd());
	std::uniform_int_distribution<> dis(0, 255);
	unsigned char keyBytes[16];
	for (int i = 0; i < 16; i++)
		keyBytes[i] = (unsigned char)dis(gen);
	std::string wsKey = base64_encode(keyBytes, 16);

	// Build HTTP upgrade request
	std::ostringstream request;
	request << "GET " << m_path << " HTTP/1.1\r\n"
			<< "Host: " << m_host << ":" << m_port << "\r\n"
			<< "Upgrade: websocket\r\n"
			<< "Connection: Upgrade\r\n"
			<< "Sec-WebSocket-Key: " << wsKey << "\r\n"
			<< "Sec-WebSocket-Version: 13\r\n"
			<< "\r\n";

	std::string reqStr = request.str();
	if (send(m_socket, reqStr.c_str(), (int)reqStr.length(), 0) == SOCKET_ERROR)
	{
		Logger::Error("[WEBSOCKET]", "Failed to send handshake request");
		closesocket(m_socket);
		m_socket = INVALID_SOCKET;
		return false;
	}

	// Receive handshake response
	char buffer[1024];
	int received = recv(m_socket, buffer, sizeof(buffer) - 1, 0);
	if (received <= 0)
	{
		Logger::Error("[WEBSOCKET]", "Failed to receive handshake response");
		closesocket(m_socket);
		m_socket = INVALID_SOCKET;
		return false;
	}

	buffer[received] = '\0';
	std::string response(buffer);

	// Check for successful upgrade
	if (response.find("101") == std::string::npos)
	{
		Logger::Error("[WEBSOCKET]", "WebSocket handshake failed: " + response.substr(0, 50));
		closesocket(m_socket);
		m_socket = INVALID_SOCKET;
		return false;
	}

	m_connected = true;
	m_reconnectAttempts = 0;

	std::ostringstream msg;
	msg << "✅ Connected to " << m_host << ":" << m_port << m_path;
	Logger::Success("[WEBSOCKET]", msg.str());

	return true;
}

void WebSocketBroadcaster::Disconnect()
{
	std::lock_guard<std::mutex> lock(m_socketMutex);

	if (m_socket != INVALID_SOCKET)
	{
		closesocket(m_socket);
		m_socket = INVALID_SOCKET;
	}
	m_connected = false;
}

bool WebSocketBroadcaster::SendWebSocketFrame(const std::string& data)
{
	if (!m_connected || m_socket == INVALID_SOCKET)
		return false;

	std::vector<unsigned char> frame;
	
	// Opcode: 0x81 = text frame with FIN bit set
	frame.push_back(0x81);

	// Payload length with mask bit set (client must mask)
	size_t len = data.length();
	if (len <= 125)
	{
		frame.push_back((unsigned char)(len | 0x80)); // 0x80 = mask bit
	}
	else if (len <= 65535)
	{
		frame.push_back(126 | 0x80);
		frame.push_back((unsigned char)((len >> 8) & 0xFF));
		frame.push_back((unsigned char)(len & 0xFF));
	}
	else
	{
		frame.push_back(127 | 0x80);
		for (int i = 7; i >= 0; i--)
			frame.push_back((unsigned char)((len >> (i * 8)) & 0xFF));
	}

	// Generate masking key
	std::random_device rd;
	std::mt19937 gen(rd());
	std::uniform_int_distribution<> dis(0, 255);
	unsigned char mask[4];
	for (int i = 0; i < 4; i++)
	{
		mask[i] = (unsigned char)dis(gen);
		frame.push_back(mask[i]);
	}

	// Masked payload
	for (size_t i = 0; i < len; i++)
	{
		frame.push_back(data[i] ^ mask[i % 4]);
	}

	// Send frame
	std::lock_guard<std::mutex> lock(m_socketMutex);
	int sent = send(m_socket, (const char*)frame.data(), (int)frame.size(), 0);
	if (sent == SOCKET_ERROR)
	{
		Logger::Error("[WEBSOCKET]", "Failed to send WebSocket frame");
		m_connected = false;
		return false;
	}

	return true;
}

void WebSocketBroadcaster::QueueData(const LapData& carState)
{
	try
	{
		SimpleJSON message = FormatLiveData(carState);
		
		std::lock_guard<std::mutex> lock(m_queueMutex);
		
		// Limit queue size to prevent memory issues
		if (m_messageQueue.size() < 1000)
		{
			m_messageQueue.push(message);
		}
	}
	catch (const std::exception& e)
	{
		Logger::Error("[QUEUE]", std::string("Exception in QueueData: ") + e.what());
	}
}

SimpleJSON WebSocketBroadcaster::FormatLiveData(const LapData& carState) const
{
	std::string playerName;
	std::string carModel;
	std::string track;

	// Convert wide strings to regular strings
	if (!carState.playerName.empty())
	{
		int size_needed = WideCharToMultiByte(CP_UTF8, 0, &carState.playerName[0], (int)carState.playerName.length(), NULL, 0, NULL, NULL);
		playerName.resize(size_needed);
		WideCharToMultiByte(CP_UTF8, 0, &carState.playerName[0], (int)carState.playerName.length(), &playerName[0], size_needed, NULL, NULL);
	}

	if (!carState.carModel.empty())
	{
		int size_needed = WideCharToMultiByte(CP_UTF8, 0, &carState.carModel[0], (int)carState.carModel.length(), NULL, 0, NULL, NULL);
		carModel.resize(size_needed);
		WideCharToMultiByte(CP_UTF8, 0, &carState.carModel[0], (int)carState.carModel.length(), &carModel[0], size_needed, NULL, NULL);
	}

	if (!carState.track.empty())
	{
		int size_needed = WideCharToMultiByte(CP_UTF8, 0, &carState.track[0], (int)carState.track.length(), NULL, 0, NULL, NULL);
		track.resize(size_needed);
		WideCharToMultiByte(CP_UTF8, 0, &carState.track[0], (int)carState.track.length(), &track[0], size_needed, NULL, NULL);
	}

	// Format lapData object
	SimpleJSON lapData;
	lapData.setInt("lapTime", carState.currentLapTime);
	lapData.setArray("sectorTimes", {0, 0, 0});
	lapData.set("isValid", "true");

	// Format main data object
	SimpleJSON data;
	data.setInt("simNum", m_simId);
	data.set("pilot-name", playerName);
	data.set("car", carModel);
	data.set("track", track);
	data.setObject("lapData", lapData);
	data.setInt("currentLap", carState.completedLaps);
	data.setInt("laps", carState.completedLaps);
	// Server expects speed in m/s, AC provides km/h, so convert
	data.setFloat("speedNow", carState.speedKmh / 3.6f);
	data.setInt("rpm", carState.rpm);
	data.setInt("maxRpm", carState.maxRpm);
	data.setInt("gear", carState.gear);
	data.setFloat("gas", carState.gas);
	data.setFloat("brake", carState.brake);
	data.setFloat("fuel", carState.fuel);
	data.setFloat("maxFuel", carState.maxFuel);
	data.setInt("position", carState.position);
	data.setInt("sessionTimeLeft", (int)carState.sessionTimeLeft);
	data.setInt("bestTime", carState.bestLapTime);
	
	// Add event name if set
	if (!m_eventName.empty())
	{
		data.set("event", m_eventName);
	}

	// Create the envelope
	SimpleJSON envelope;
	envelope.set("type", "simulator-update");
	envelope.setObject("data", data);

	return envelope;
}

void WebSocketBroadcaster::Start()
{
	if (m_running)
	{
		Logger::Warning("[WEBSOCKET]", "Broadcaster already running");
		return;
	}

	m_running = true;
	m_senderThread = std::thread(&WebSocketBroadcaster::SenderLoop, this);
	Logger::Success("[WEBSOCKET]", "WebSocket broadcaster started");
}

void WebSocketBroadcaster::Stop()
{
	if (!m_running)
		return;

	m_running = false;

	if (m_senderThread.joinable())
	{
		m_senderThread.join();
	}

	Disconnect();
	Logger::Info("[WEBSOCKET]", "WebSocket broadcaster stopped");
}

bool WebSocketBroadcaster::IsRunning() const
{
	return m_running;
}

void WebSocketBroadcaster::SetEventName(const std::string& eventName)
{
	m_eventName = eventName;
	Logger::Info("[WEBSOCKET]", "Event name set to: " + eventName);
}

std::string WebSocketBroadcaster::GetEventName() const
{
	return m_eventName;
}

void WebSocketBroadcaster::SenderLoop()
{
	int messagesSent = 0;
	auto lastLogTime = std::chrono::steady_clock::now();

	while (m_running)
	{
		// Try to connect if not connected
		if (!m_connected)
		{
			if (!Connect())
			{
				ReconnectWithBackoff();
				continue;
			}
		}

		// Process queue
		SimpleJSON message;
		bool hasMessage = false;

		{
			std::lock_guard<std::mutex> lock(m_queueMutex);
			if (!m_messageQueue.empty())
			{
				message = m_messageQueue.front();
				m_messageQueue.pop();
				hasMessage = true;
			}
		}

		if (hasMessage)
		{
			if (SendMessage(message))
			{
				messagesSent++;

				auto now = std::chrono::steady_clock::now();
				auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - lastLogTime).count();
				
				if (elapsed >= 5)
				{
					std::ostringstream msg;
					msg << "📤 Sent " << messagesSent << " messages to WebSocket";
					Logger::Info("[WEBSOCKET]", msg.str());
					lastLogTime = now;
				}
			}
			else
			{
				// Failed to send, push back to queue
				std::lock_guard<std::mutex> lock(m_queueMutex);
				// Don't push back to avoid infinite loop, just log
				Logger::Warning("[WEBSOCKET]", "Failed to send message, will reconnect");
				Disconnect();
			}
		}
		else
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
	}
}

bool WebSocketBroadcaster::SendMessage(const SimpleJSON& message)
{
	std::string jsonStr = message.dump();
	return SendWebSocketFrame(jsonStr);
}

void WebSocketBroadcaster::ReconnectWithBackoff()
{
	int attempts = m_reconnectAttempts.load();
	int delay = 1;
	
	// Exponential backoff: 1, 2, 4, 8, 16, 32, 60, 60...
	for (int i = 0; i < attempts && i < 6; i++)
	{
		delay = delay * 2;
	}
	if (delay > 60) delay = 60;

	std::ostringstream msg;
	msg << "Reconnecting in " << delay << " seconds (attempt " << (attempts + 1) << ")...";
	Logger::Info("[WEBSOCKET]", msg.str());

	// Sleep in small intervals to allow stopping
	for (int i = 0; i < delay * 10 && m_running; i++)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	}
	
	m_reconnectAttempts++;
}

WebSocketBroadcaster::BroadcasterStats WebSocketBroadcaster::GetStats() const
{
	BroadcasterStats stats;
	stats.currentQueueSize = m_messageQueue.size();
	return stats;
}
