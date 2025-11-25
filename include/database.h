#pragma once

#include <string>
#include <vector>
#include <memory>
#include <ctime>
#include "SharedFileOut.h"

struct LapRecord
{
	int id;
	std::wstring playerName;
	std::wstring carModel;
	std::wstring track;
	int lapTimeMs;
	std::string lapTimeFormatted;  // MM:SS.mmm
	int sessionType;
	int position;
	int acStatus;
	time_t timestamp;
	bool isBestLap;

	LapRecord()
		: id(0), lapTimeMs(0), sessionType(0), position(0), 
		  acStatus(0), timestamp(0), isBestLap(false)
	{
	}
};

class Database
{
private:
	std::string m_dbPath;
	void* m_sqlite3db;  // Opaque handle to sqlite3 database

	bool ExecuteSQL(const std::string& sql);
	std::string FormatLapTime(int milliseconds) const;

public:
	Database(const std::string& dbPath = "data/laps.db");
	~Database();

	bool Initialize();
	bool SaveLap(const LapRecord& lap);
	std::vector<LapRecord> GetBestLaps(const std::wstring& car = L"", const std::wstring& track = L"", int limit = 10);
	
	struct Stats
	{
		int totalLaps;
		int bestLapMs;
		double avgLapMs;
		int worstLapMs;
		int sessionCount;

		Stats() : totalLaps(0), bestLapMs(0), avgLapMs(0), worstLapMs(0), sessionCount(0) {}
	};

	Stats GetStats(const std::wstring& car = L"", const std::wstring& track = L"");
	bool Close();
};
