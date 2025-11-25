#pragma once

#include <string>
#include <map>
#include <windows.h>
#include "SharedFileOut.h"

struct LapData
{
	// Static Info
	std::wstring playerName;
	std::wstring carModel;
	std::wstring track;
	int maxRpm;
	float maxFuel;
	float trackLength;

	// Graphics Info
	int completedLaps;
	int position;
	int currentLapTime;
	int lastLapTime;
	int bestLapTime;
	int isInPit;
	float sessionTimeLeft;
	AC_STATUS status;
	float normalizedCarPosition;  // 0.0 to 1.0 - position along track
	float carCoordinates[3];      // X, Y, Z world coordinates

	// Physics Info
	float speedKmh;
	float speedMs;
	int rpm;
	int gear;
	float gas;
	float brake;
	float clutch;
	float fuel;
	float steerAngle;
};

class ACSharedMemory
{
private:
	HANDLE m_hMapFilePhysics;
	HANDLE m_hMapFileGraphics;
	HANDLE m_hMapFileStatic;

	unsigned char* m_physicsBuffer;
	unsigned char* m_graphicsBuffer;
	unsigned char* m_staticBuffer;

	int m_lastCompletedLaps;
	bool m_connected;

	std::wstring WCharToWString(const wchar_t* str, size_t maxLen);
	int MillisecondsFromTimeString(const wchar_t* timeStr);

public:
	ACSharedMemory();
	~ACSharedMemory();

	bool Connect();
	void Disconnect();
	bool IsConnected() const;

	LapData ReadLapData();
	bool HasNewLap(LapData& outLapData);

private:
	SPageFilePhysics* GetPhysicsData() const;
	SPageFileGraphic* GetGraphicsData() const;
	SPageFileStatic* GetStaticData() const;
};
