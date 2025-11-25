#include "stdafx.h"
#include "lap_tracker.h"
#include "logger.h"
#include <chrono>
#include <thread>
#include <sstream>
#include <iomanip>

LapTracker::LapTracker()
	: m_running(false), m_onLapDetected(nullptr), m_onLapSaved(nullptr)
{
	m_acReader = std::make_unique<ACSharedMemory>();
	m_database = std::make_unique<Database>("data/laps.db");
}

LapTracker::~LapTracker()
{
	Stop();
}

bool LapTracker::Initialize()
{
	try
	{
		// Connect to AC shared memory
		if (!m_acReader->Connect())
		{
			Logger::Error("[LAP_TRACKER]", "Failed to connect to AC shared memory");
			return false;
		}

		// Initialize database
		if (!m_database->Initialize())
		{
			Logger::Error("[LAP_TRACKER]", "Failed to initialize database");
			return false;
		}

		Logger::Success("[LAP_TRACKER]", "LapTracker initialized successfully");
		return true;
	}
	catch (const std::exception& e)
	{
		Logger::Error("[LAP_TRACKER]", std::string("Exception in Initialize: ") + e.what());
		return false;
	}
}

void LapTracker::Start()
{
	if (m_running)
	{
		Logger::Warning("[LAP_TRACKER]", "LapTracker already running");
		return;
	}

	m_running = true;
	m_trackerThread = std::thread(&LapTracker::TrackerLoop, this);
	Logger::Success("[LAP_TRACKER]", "LapTracker started");
}

void LapTracker::Stop()
{
	if (!m_running)
		return;

	m_running = false;

	if (m_trackerThread.joinable())
	{
		m_trackerThread.join();
	}

	m_acReader->Disconnect();
	m_database->Close();

	Logger::Info("[LAP_TRACKER]", "LapTracker stopped");
}

bool LapTracker::IsRunning() const
{
	return m_running;
}

void LapTracker::TrackerLoop()
{
	try
	{
		const int updateIntervalMs = 1;  // 1ms interval
		auto lastLogTime = std::chrono::high_resolution_clock::now();

		while (m_running)
		{
			LapData lapData;

			// Check for new lap
			if (m_acReader->HasNewLap(lapData))
			{
				LogLapData(lapData);

				// Callback for external systems (WebSocket, GUI)
				if (m_onLapDetected)
				{
					m_onLapDetected(lapData);
				}

				// Validate lap
				if (ValidateLap(lapData))
				{
					// Save to database
					LapRecord record;
					record.playerName = lapData.playerName;
					record.carModel = lapData.carModel;
					record.track = lapData.track;
					record.lapTimeMs = lapData.lastLapTime;
					record.sessionType = lapData.status;
					record.position = lapData.position;
					record.acStatus = lapData.status;

					if (m_database->SaveLap(record))
					{
						LogValidatedLap(record);

						if (m_onLapSaved)
						{
							m_onLapSaved(record);
						}
					}
				}
				else
				{
					Logger::Warning("[LAP_TRACKER]", "Lap validation failed");
				}
			}
			else
			{
				// Log current lap data periodically (every 2 seconds)
				auto now = std::chrono::high_resolution_clock::now();
				auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastLogTime);

				if (elapsed.count() >= 2000)
				{
					lapData = m_acReader->ReadLapData();
					if (lapData.speedKmh > 0)
					{
						LogLapData(lapData);
					}
					lastLogTime = now;
				}
			}

			std::this_thread::sleep_for(std::chrono::milliseconds(updateIntervalMs));
		}
	}
	catch (const std::exception& e)
	{
		Logger::Error("[LAP_TRACKER]", std::string("Exception in TrackerLoop: ") + e.what());
		m_running = false;
	}
}

bool LapTracker::ValidateLap(const LapData& lapData)
{
	// Minimum lap time: 10 seconds
	const int minLapTimeMs = 10000;
	// Maximum lap time: 10 minutes
	const int maxLapTimeMs = 600000;

	if (lapData.lastLapTime < minLapTimeMs)
	{
		Logger::Warning("[LAP_TRACKER]", "Lap too short");
		return false;
	}

	if (lapData.lastLapTime > maxLapTimeMs)
	{
		Logger::Warning("[LAP_TRACKER]", "Lap too long");
		return false;
	}

	if (lapData.isInPit)
	{
		Logger::Warning("[LAP_TRACKER]", "Lap completed in pit");
		return false;
	}

	return true;
}

void LapTracker::LogLapData(const LapData& lapData)
{
	std::ostringstream msg;
	msg << std::fixed << std::setprecision(1)
		<< "🎮 " << ConvertWStringToString(lapData.playerName)
		<< " @ " << std::setw(3) << lapData.speedKmh << " km/h | "
		<< "RPM: " << std::setw(5) << lapData.rpm << " | "
		<< "Gear: " << lapData.gear << " | "
		<< "Fuel: " << lapData.fuel << "L | "
		<< "Lap: " << lapData.completedLaps << " | "
		<< "LapTime: " << lapData.currentLapTime << "ms";

	Logger::Info("[AC]", msg.str());
}

void LapTracker::LogValidatedLap(const LapRecord& lap)
{
	int totalSeconds = lap.lapTimeMs / 1000;
	int ms = lap.lapTimeMs % 1000;
	int minutes = totalSeconds / 60;
	int seconds = totalSeconds % 60;

	std::ostringstream timeStr;
	timeStr << std::setfill('0')
		<< std::setw(2) << minutes << ":"
		<< std::setw(2) << seconds << "."
		<< std::setw(3) << ms;

	std::ostringstream msg;
	msg << "✅ Lap validated: " << timeStr.str() << "s - "
		<< ConvertWStringToString(lap.playerName) << " @ "
		<< ConvertWStringToString(lap.track) << " in "
		<< ConvertWStringToString(lap.carModel);

	Logger::Success("[LAP_TRACKER]", msg.str());
}
