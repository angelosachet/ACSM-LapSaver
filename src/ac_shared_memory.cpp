#include "stdafx.h"
#include "ac_shared_memory.h"
#include "logger.h"
#include <cstring>
#include <cwchar>
#include <sstream>
#include <iomanip>

ACSharedMemory::ACSharedMemory()
	: m_hMapFilePhysics(nullptr), m_hMapFileGraphics(nullptr), m_hMapFileStatic(nullptr),
	  m_physicsBuffer(nullptr), m_graphicsBuffer(nullptr), m_staticBuffer(nullptr),
	  m_lastCompletedLaps(0), m_connected(false)
{
}

ACSharedMemory::~ACSharedMemory()
{
	Disconnect();
}

bool ACSharedMemory::Connect()
{
	try
	{
		// Physics
		m_hMapFilePhysics = OpenFileMappingW(FILE_MAP_READ, FALSE, L"Local\\acpmf_physics");
		if (!m_hMapFilePhysics)
		{
			Logger::Error("[AC]", "Failed to open physics shared memory");
			return false;
		}

		m_physicsBuffer = (unsigned char*)MapViewOfFile(m_hMapFilePhysics, FILE_MAP_READ, 0, 0, sizeof(SPageFilePhysics));
		if (!m_physicsBuffer)
		{
			CloseHandle(m_hMapFilePhysics);
			Logger::Error("[AC]", "Failed to map physics buffer");
			return false;
		}

		// Graphics
		m_hMapFileGraphics = OpenFileMappingW(FILE_MAP_READ, FALSE, L"Local\\acpmf_graphics");
		if (!m_hMapFileGraphics)
		{
			UnmapViewOfFile(m_physicsBuffer);
			CloseHandle(m_hMapFilePhysics);
			Logger::Error("[AC]", "Failed to open graphics shared memory");
			return false;
		}

		m_graphicsBuffer = (unsigned char*)MapViewOfFile(m_hMapFileGraphics, FILE_MAP_READ, 0, 0, sizeof(SPageFileGraphic));
		if (!m_graphicsBuffer)
		{
			CloseHandle(m_hMapFileGraphics);
			UnmapViewOfFile(m_physicsBuffer);
			CloseHandle(m_hMapFilePhysics);
			Logger::Error("[AC]", "Failed to map graphics buffer");
			return false;
		}

		// Static
		m_hMapFileStatic = OpenFileMappingW(FILE_MAP_READ, FALSE, L"Local\\acpmf_static");
		if (!m_hMapFileStatic)
		{
			UnmapViewOfFile(m_graphicsBuffer);
			CloseHandle(m_hMapFileGraphics);
			UnmapViewOfFile(m_physicsBuffer);
			CloseHandle(m_hMapFilePhysics);
			Logger::Error("[AC]", "Failed to open static shared memory");
			return false;
		}

		m_staticBuffer = (unsigned char*)MapViewOfFile(m_hMapFileStatic, FILE_MAP_READ, 0, 0, sizeof(SPageFileStatic));
		if (!m_staticBuffer)
		{
			CloseHandle(m_hMapFileStatic);
			UnmapViewOfFile(m_graphicsBuffer);
			CloseHandle(m_hMapFileGraphics);
			UnmapViewOfFile(m_physicsBuffer);
			CloseHandle(m_hMapFilePhysics);
			Logger::Error("[AC]", "Failed to map static buffer");
			return false;
		}

		m_connected = true;
		Logger::Success("[AC]", "Connected to Assetto Corsa shared memory");
		return true;
	}
	catch (const std::exception& e)
	{
		Logger::Error("[AC]", std::string("Exception during connect: ") + e.what());
		return false;
	}
}

void ACSharedMemory::Disconnect()
{
	if (m_staticBuffer)
	{
		UnmapViewOfFile(m_staticBuffer);
		m_staticBuffer = nullptr;
	}
	if (m_hMapFileStatic)
	{
		CloseHandle(m_hMapFileStatic);
		m_hMapFileStatic = nullptr;
	}

	if (m_graphicsBuffer)
	{
		UnmapViewOfFile(m_graphicsBuffer);
		m_graphicsBuffer = nullptr;
	}
	if (m_hMapFileGraphics)
	{
		CloseHandle(m_hMapFileGraphics);
		m_hMapFileGraphics = nullptr;
	}

	if (m_physicsBuffer)
	{
		UnmapViewOfFile(m_physicsBuffer);
		m_physicsBuffer = nullptr;
	}
	if (m_hMapFilePhysics)
	{
		CloseHandle(m_hMapFilePhysics);
		m_hMapFilePhysics = nullptr;
	}

	m_connected = false;
}

bool ACSharedMemory::IsConnected() const
{
	return m_connected;
}

SPageFilePhysics* ACSharedMemory::GetPhysicsData() const
{
	return (SPageFilePhysics*)m_physicsBuffer;
}

SPageFileGraphic* ACSharedMemory::GetGraphicsData() const
{
	return (SPageFileGraphic*)m_graphicsBuffer;
}

SPageFileStatic* ACSharedMemory::GetStaticData() const
{
	return (SPageFileStatic*)m_staticBuffer;
}

std::wstring ACSharedMemory::WCharToWString(const wchar_t* str, size_t maxLen)
{
	if (!str) return L"";
	
	size_t len = 0;
	while (len < maxLen && str[len] != L'\0')
		len++;

	return std::wstring(str, len);
}

LapData ACSharedMemory::ReadLapData()
{
	LapData data;

	if (!m_connected)
	{
		return data;
	}

	try
	{
		SPageFilePhysics* physics = GetPhysicsData();
		SPageFileGraphic* graphics = GetGraphicsData();
		SPageFileStatic* statik = GetStaticData();

		if (!physics || !graphics || !statik)
		{
			return data;
		}

		// Static Info
		data.playerName = WCharToWString(statik->playerNick, 32);
		data.carModel = WCharToWString(statik->carModel, 32);
		data.track = WCharToWString(statik->track, 32);
		data.maxRpm = statik->maxRpm;
		data.maxFuel = statik->maxFuel;
		data.trackLength = statik->trackSPlineLength;

		// Graphics Info
		data.completedLaps = graphics->completedLaps;
		data.position = graphics->position;
		data.currentLapTime = graphics->iCurrentTime;
		data.lastLapTime = graphics->iLastTime;
		data.bestLapTime = graphics->iBestTime;
		data.isInPit = graphics->isInPit;
		data.sessionTimeLeft = graphics->sessionTimeLeft;
		data.status = graphics->status;
		data.normalizedCarPosition = graphics->normalizedCarPosition;
		data.carCoordinates[0] = graphics->carCoordinates[0];
		data.carCoordinates[1] = graphics->carCoordinates[1];
		data.carCoordinates[2] = graphics->carCoordinates[2];

		// Physics Info
		data.speedKmh = physics->speedKmh;
		data.speedMs = data.speedKmh / 3.6f;
		data.rpm = physics->rpms;
		data.gear = physics->gear;
		data.gas = physics->gas;
		data.brake = physics->brake;
		data.clutch = physics->clutch;
		data.fuel = physics->fuel;
		data.steerAngle = physics->steerAngle;
	}
	catch (const std::exception& e)
	{
		Logger::Error("[AC]", std::string("Exception in ReadLapData: ") + e.what());
	}

	return data;
}

bool ACSharedMemory::HasNewLap(LapData& outLapData)
{
	outLapData = ReadLapData();

	if (outLapData.completedLaps > m_lastCompletedLaps && outLapData.lastLapTime > 0)
	{
		m_lastCompletedLaps = outLapData.completedLaps;
		return true;
	}

	m_lastCompletedLaps = outLapData.completedLaps;
	return false;
}
