#pragma once

#include <iostream>
#include <sstream>
#include <iomanip>
#include <ctime>

class Logger
{
public:
	enum LogLevel
	{
		LOG_INFO = 0,
		LOG_WARNING = 1,
		LOG_ERROR = 2,
		LOG_SUCCESS = 3,
		LOG_DEBUG = 4
	};

	static void Log(LogLevel level, const std::string& prefix, const std::string& message)
	{
		auto now = std::time(nullptr);
		auto tm = *std::localtime(&now);

		std::ostringstream oss;
		oss << std::put_time(&tm, "%H:%M:%S");

		std::string levelStr;
		switch (level)
		{
		case LOG_INFO:    levelStr = "[INFO]"; break;
		case LOG_WARNING: levelStr = "[WARN]"; break;
		case LOG_ERROR:   levelStr = "[ERR ]"; break;
		case LOG_SUCCESS: levelStr = "[OK  ]"; break;
		case LOG_DEBUG:   levelStr = "[DBG ]"; break;
		}

		std::cout << "[" << oss.str().c_str() << "] " << levelStr.c_str() << " " 
		          << prefix.c_str() << " " << message.c_str() << std::endl;
	}

	static void Info(const std::string& prefix, const std::string& message)
	{
		Log(LOG_INFO, prefix, message);
	}

	static void Warning(const std::string& prefix, const std::string& message)
	{
		Log(LOG_WARNING, prefix, message);
	}

	static void Error(const std::string& prefix, const std::string& message)
	{
		Log(LOG_ERROR, prefix, message);
	}

	static void Success(const std::string& prefix, const std::string& message)
	{
		Log(LOG_SUCCESS, prefix, message);
	}

	static void Debug(const std::string& prefix, const std::string& message)
	{
		Log(LOG_DEBUG, prefix, message);
	}
};
