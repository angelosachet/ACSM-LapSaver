#pragma once

#include <string>
#include <queue>
#include <thread>
#include <atomic>
#include <map>
#include <mutex>
#include "ac_shared_memory.h"

// Simple JSON class to avoid external dependencies
class SimpleJSON
{
public:
	std::string dump() const;
	void set(const std::string& key, const std::string& value);
	void setInt(const std::string& key, int value);
	void setFloat(const std::string& key, float value);
	void setArray(const std::string& key, const std::vector<int>& values);
	void setObject(const std::string& key, const SimpleJSON& obj);

private:
	std::map<std::string, std::string> m_values;
	std::map<std::string, SimpleJSON> m_objects;
	std::map<std::string, std::vector<int>> m_arrays;
};

class WebSocketBroadcaster
{
private:
	std::string m_serverUrl;
	std::string m_host;
	std::string m_path;
	int m_port;
	int m_simId;
	std::string m_eventName;
	SOCKET m_socket;
	bool m_connected;
	std::queue<SimpleJSON> m_messageQueue;
	std::thread m_senderThread;
	std::atomic<bool> m_running;
	std::atomic<int> m_reconnectAttempts;
	std::mutex m_queueMutex;
	std::mutex m_socketMutex;

	void SenderLoop();
	SimpleJSON FormatLiveData(const LapData& carState) const;
	bool SendMessage(const SimpleJSON& message);
	void ReconnectWithBackoff();
	bool Connect();
	void Disconnect();
	bool SendWebSocketFrame(const std::string& data);
	void ParseUrl(const std::string& url);

public:
	WebSocketBroadcaster(const std::string& serverUrl = "ws://181.214.95.75:7080/input", int simId = 1);
	~WebSocketBroadcaster();

	void QueueData(const LapData& carState);
	void Start();
	void Stop();
	bool IsRunning() const;
	void SetEventName(const std::string& eventName);
	std::string GetEventName() const;

	// Stats
	struct BroadcasterStats
	{
		int totalMessagesSent;
		int totalQueued;
		int currentQueueSize;
		BroadcasterStats() : totalMessagesSent(0), totalQueued(0), currentQueueSize(0) {}
	};

	BroadcasterStats GetStats() const;
};
