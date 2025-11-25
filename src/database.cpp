#include "stdafx.h"
#include "database.h"
#include "logger.h"
#include <sqlite3.h>
#include <sstream>
#include <iomanip>
#include <ctime>
#include <codecvt>
#include <locale>

std::string ConvertWStringToString(const std::wstring& wstr)
{
	if (wstr.empty()) return std::string();
	
	int size_needed = WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.length(), NULL, 0, NULL, NULL);
	std::string str(size_needed, 0);
	WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.length(), &str[0], size_needed, NULL, NULL);
	return str;
}

Database::Database(const std::string& dbPath)
	: m_dbPath(dbPath), m_sqlite3db(nullptr)
{
}

Database::~Database()
{
	Close();
}

bool Database::Initialize()
{
	try
	{
		int rc = sqlite3_open(m_dbPath.c_str(), (sqlite3**)&m_sqlite3db);
		if (rc != SQLITE_OK)
		{
			Logger::Error("[DB]", std::string("Failed to open database: ") + sqlite3_errmsg((sqlite3*)m_sqlite3db));
			return false;
		}

		// Create table if not exists
		const char* createTableSQL = R"(
			CREATE TABLE IF NOT EXISTS laps (
				id INTEGER PRIMARY KEY AUTOINCREMENT,
				player_name TEXT NOT NULL,
				car_model TEXT NOT NULL,
				track TEXT NOT NULL,
				lap_time_ms INTEGER NOT NULL,
				lap_time_formatted TEXT,
				best_lap INTEGER DEFAULT 0,
				session_type INTEGER,
				position INTEGER,
				status INTEGER,
				timestamp DATETIME DEFAULT CURRENT_TIMESTAMP,
				UNIQUE(player_name, car_model, track, lap_time_ms, timestamp)
			);
			
			CREATE INDEX IF NOT EXISTS idx_player_car_track 
			ON laps(player_name, car_model, track);
			
			CREATE INDEX IF NOT EXISTS idx_lap_time 
			ON laps(lap_time_ms);
			
			CREATE INDEX IF NOT EXISTS idx_timestamp 
			ON laps(timestamp);
		)";

		rc = sqlite3_exec((sqlite3*)m_sqlite3db, createTableSQL, nullptr, nullptr, nullptr);
		if (rc != SQLITE_OK)
		{
			Logger::Error("[DB]", std::string("Failed to create table: ") + sqlite3_errmsg((sqlite3*)m_sqlite3db));
			return false;
		}

		Logger::Success("[DB]", "Database initialized successfully");
		return true;
	}
	catch (const std::exception& e)
	{
		Logger::Error("[DB]", std::string("Exception in Initialize: ") + e.what());
		return false;
	}
}

std::string Database::FormatLapTime(int milliseconds) const
{
	int totalSeconds = milliseconds / 1000;
	int ms = milliseconds % 1000;
	int minutes = totalSeconds / 60;
	int seconds = totalSeconds % 60;

	std::ostringstream oss;
	oss << std::setfill('0') 
		<< std::setw(2) << minutes << ":"
		<< std::setw(2) << seconds << "."
		<< std::setw(3) << ms;

	return oss.str();
}

bool Database::SaveLap(const LapRecord& lap)
{
	try
	{
		std::string playerName = ConvertWStringToString(lap.playerName);
		std::string carModel = ConvertWStringToString(lap.carModel);
		std::string track = ConvertWStringToString(lap.track);
		std::string lapTimeFormatted = FormatLapTime(lap.lapTimeMs);

		std::ostringstream sql;
		sql << "INSERT INTO laps (player_name, car_model, track, lap_time_ms, lap_time_formatted, "
			<< "best_lap, session_type, position, status, timestamp) "
			<< "VALUES ('" << playerName << "', '" << carModel << "', '" << track << "', "
			<< lap.lapTimeMs << ", '" << lapTimeFormatted << "', "
			<< (lap.isBestLap ? 1 : 0) << ", " << lap.sessionType << ", " << lap.position 
			<< ", " << lap.acStatus << ", datetime('now'));";

		int rc = sqlite3_exec((sqlite3*)m_sqlite3db, sql.str().c_str(), nullptr, nullptr, nullptr);
		if (rc != SQLITE_OK)
		{
			Logger::Error("[DB]", std::string("Failed to save lap: ") + sqlite3_errmsg((sqlite3*)m_sqlite3db));
			return false;
		}

		std::ostringstream msg;
		msg << "Lap saved - " << playerName << " @ " << track << " in " << carModel 
			<< " - Time: " << lapTimeFormatted;
		Logger::Success("[DB]", msg.str());

		return true;
	}
	catch (const std::exception& e)
	{
		Logger::Error("[DB]", std::string("Exception in SaveLap: ") + e.what());
		return false;
	}
}

std::vector<LapRecord> Database::GetBestLaps(const std::wstring& car, const std::wstring& track, int limit)
{
	std::vector<LapRecord> results;

	try
	{
		std::ostringstream sql;
		sql << "SELECT id, player_name, car_model, track, lap_time_ms, lap_time_formatted, "
			<< "best_lap, session_type, position, status, timestamp "
			<< "FROM laps WHERE 1=1";

		if (!car.empty())
		{
			std::string carStr = ConvertWStringToString(car);
			sql << " AND car_model = '" << carStr << "'";
		}

		if (!track.empty())
		{
			std::string trackStr = ConvertWStringToString(track);
			sql << " AND track = '" << trackStr << "'";
		}

		sql << " ORDER BY lap_time_ms ASC LIMIT " << limit << ";";

		sqlite3_stmt* stmt;
		int rc = sqlite3_prepare_v2((sqlite3*)m_sqlite3db, sql.str().c_str(), -1, &stmt, nullptr);
		if (rc != SQLITE_OK)
		{
			Logger::Error("[DB]", std::string("Failed to prepare query: ") + sqlite3_errmsg((sqlite3*)m_sqlite3db));
			return results;
		}

		while (sqlite3_step(stmt) == SQLITE_ROW)
		{
			LapRecord record;
			record.id = sqlite3_column_int(stmt, 0);

			const char* playerName = (const char*)sqlite3_column_text(stmt, 1);
			record.playerName = std::wstring(playerName, playerName + strlen(playerName));

			const char* carModel = (const char*)sqlite3_column_text(stmt, 2);
			record.carModel = std::wstring(carModel, carModel + strlen(carModel));

			const char* trackName = (const char*)sqlite3_column_text(stmt, 3);
			record.track = std::wstring(trackName, trackName + strlen(trackName));

			record.lapTimeMs = sqlite3_column_int(stmt, 4);
			const char* timeFormatted = (const char*)sqlite3_column_text(stmt, 5);
			record.lapTimeFormatted = timeFormatted ? timeFormatted : "";
			record.isBestLap = sqlite3_column_int(stmt, 6) != 0;
			record.sessionType = sqlite3_column_int(stmt, 7);
			record.position = sqlite3_column_int(stmt, 8);
			record.acStatus = sqlite3_column_int(stmt, 9);

			results.push_back(record);
		}

		sqlite3_finalize(stmt);
	}
	catch (const std::exception& e)
	{
		Logger::Error("[DB]", std::string("Exception in GetBestLaps: ") + e.what());
	}

	return results;
}

Database::Stats Database::GetStats(const std::wstring& car, const std::wstring& track)
{
	Stats stats;

	try
	{
		std::ostringstream sql;
		sql << "SELECT COUNT(*), MIN(lap_time_ms), MAX(lap_time_ms), AVG(lap_time_ms) "
			<< "FROM laps WHERE 1=1";

		if (!car.empty())
		{
			std::string carStr = ConvertWStringToString(car);
			sql << " AND car_model = '" << carStr << "'";
		}

		if (!track.empty())
		{
			std::string trackStr = ConvertWStringToString(track);
			sql << " AND track = '" << trackStr << "'";
		}

		sql << ";";

		sqlite3_stmt* stmt;
		int rc = sqlite3_prepare_v2((sqlite3*)m_sqlite3db, sql.str().c_str(), -1, &stmt, nullptr);
		if (rc == SQLITE_OK && sqlite3_step(stmt) == SQLITE_ROW)
		{
			stats.totalLaps = sqlite3_column_int(stmt, 0);
			stats.bestLapMs = sqlite3_column_int(stmt, 1);
			stats.worstLapMs = sqlite3_column_int(stmt, 2);
			stats.avgLapMs = sqlite3_column_double(stmt, 3);
		}

		sqlite3_finalize(stmt);
	}
	catch (const std::exception& e)
	{
		Logger::Error("[DB]", std::string("Exception in GetStats: ") + e.what());
	}

	return stats;
}

bool Database::Close()
{
	if (m_sqlite3db)
	{
		sqlite3_close((sqlite3*)m_sqlite3db);
		m_sqlite3db = nullptr;
		Logger::Info("[DB]", "Database closed");
		return true;
	}
	return false;
}

bool Database::ExecuteSQL(const std::string& sql)
{
	try
	{
		int rc = sqlite3_exec((sqlite3*)m_sqlite3db, sql.c_str(), nullptr, nullptr, nullptr);
		return rc == SQLITE_OK;
	}
	catch (const std::exception& e)
	{
		Logger::Error("[DB]", std::string("Exception in ExecuteSQL: ") + e.what());
		return false;
	}
}
