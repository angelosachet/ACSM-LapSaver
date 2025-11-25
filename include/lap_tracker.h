#pragma once

#include <thread>
#include <atomic>
#include <memory>
#include <string>
#include "ac_shared_memory.h"
#include "database.h"

std::string ConvertWStringToString(const std::wstring& wstr);

class LapTracker
{
private:
	std::unique_ptr<ACSharedMemory> m_acReader;
	std::unique_ptr<Database> m_database;
	std::thread m_trackerThread;
	std::atomic<bool> m_running;

	void TrackerLoop();
	bool ValidateLap(const LapData& lapData);
	void LogLapData(const LapData& lapData);
	void LogValidatedLap(const LapRecord& lap);

public:
	LapTracker();
	~LapTracker();

	bool Initialize();
	void Start();
	void Stop();
	bool IsRunning() const;

	// Callbacks for external systems (WebSocket, GUI, etc)
	typedef void(*OnLapDetectedCallback)(const LapData&);
	typedef void(*OnLapSavedCallback)(const LapRecord&);

	OnLapDetectedCallback m_onLapDetected;
	OnLapSavedCallback m_onLapSaved;
};
