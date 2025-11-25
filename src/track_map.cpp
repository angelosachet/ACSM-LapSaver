#include "stdafx.h"
#include "track_map.h"
#include "logger.h"
#include <fstream>
#include <sstream>
#include <algorithm>
#include <direct.h>

TrackMap::TrackMap()
	: m_isRecording(false), m_lastRecordedPos(-1.0f),
	  m_minX(0), m_maxX(0), m_minZ(0), m_maxZ(0)
{
}

TrackMap::~TrackMap()
{
	if (m_isRecording)
	{
		StopRecording();
	}
}

void TrackMap::StartRecording(const std::string& trackName)
{
	std::lock_guard<std::mutex> lock(m_mutex);
	
	m_trackName = trackName;
	m_trackPoints.clear();
	m_isRecording = true;
	m_lastRecordedPos = -1.0f;
	
	Logger::Info("[TRACKMAP]", "Started recording track: " + trackName);
}

void TrackMap::StopRecording()
{
	std::lock_guard<std::mutex> lock(m_mutex);
	
	m_isRecording = false;
	UpdateBounds();
	
	Logger::Info("[TRACKMAP]", "Stopped recording. Total points: " + std::to_string(m_trackPoints.size()));
}

void TrackMap::AddPoint(float x, float z, float normalizedPos)
{
	std::lock_guard<std::mutex> lock(m_mutex);
	
	if (!m_isRecording)
		return;
	
	// Only record if we've moved enough (every 0.5% of track)
	float minDelta = 0.005f;
	
	if (m_lastRecordedPos >= 0 && std::abs(normalizedPos - m_lastRecordedPos) < minDelta)
	{
		// Handle wrap-around at start/finish
		if (!(m_lastRecordedPos > 0.99f && normalizedPos < 0.01f))
		{
			return;
		}
	}
	
	TrackPoint point;
	point.x = x;
	point.z = z;
	point.normalizedPos = normalizedPos;
	
	m_trackPoints.push_back(point);
	m_lastRecordedPos = normalizedPos;
}

bool TrackMap::LoadTrack(const std::string& trackName)
{
	std::lock_guard<std::mutex> lock(m_mutex);
	
	std::string filePath = GetTrackFilePath(trackName);
	std::ifstream file(filePath);
	
	if (!file.is_open())
	{
		Logger::Warning("[TRACKMAP]", "Track file not found: " + filePath);
		return false;
	}
	
	m_trackPoints.clear();
	m_trackName = trackName;
	
	std::string line;
	// Skip header
	std::getline(file, line);
	
	while (std::getline(file, line))
	{
		std::istringstream iss(line);
		TrackPoint point;
		char comma;
		
		if (iss >> point.normalizedPos >> comma >> point.x >> comma >> point.z)
		{
			m_trackPoints.push_back(point);
		}
	}
	
	file.close();
	UpdateBounds();
	
	Logger::Success("[TRACKMAP]", "Loaded track: " + trackName + " (" + std::to_string(m_trackPoints.size()) + " points)");
	return true;
}

bool TrackMap::SaveTrack()
{
	std::lock_guard<std::mutex> lock(m_mutex);
	
	if (m_trackPoints.empty())
	{
		Logger::Warning("[TRACKMAP]", "No track data to save");
		return false;
	}
	
	// Create tracks directory if it doesn't exist
	_mkdir("tracks");
	
	std::string filePath = GetTrackFilePath(m_trackName);
	std::ofstream file(filePath);
	
	if (!file.is_open())
	{
		Logger::Error("[TRACKMAP]", "Failed to create track file: " + filePath);
		return false;
	}
	
	// Sort points by normalized position
	std::vector<TrackPoint> sortedPoints = m_trackPoints;
	std::sort(sortedPoints.begin(), sortedPoints.end(), 
		[](const TrackPoint& a, const TrackPoint& b) {
			return a.normalizedPos < b.normalizedPos;
		});
	
	// Write header
	file << "pos,x,z\n";
	
	// Write points
	for (const auto& point : sortedPoints)
	{
		file << point.normalizedPos << "," << point.x << "," << point.z << "\n";
	}
	
	file.close();
	
	Logger::Success("[TRACKMAP]", "Saved track to: " + filePath);
	return true;
}

std::vector<TrackPoint> TrackMap::GetTrackPoints() const
{
	std::lock_guard<std::mutex> lock(const_cast<std::mutex&>(m_mutex));
	return m_trackPoints;
}

void TrackMap::GetBounds(float& minX, float& maxX, float& minZ, float& maxZ) const
{
	minX = m_minX;
	maxX = m_maxX;
	minZ = m_minZ;
	maxZ = m_maxZ;
}

void TrackMap::WorldToNormalized(float worldX, float worldZ, float& normX, float& normZ) const
{
	float rangeX = m_maxX - m_minX;
	float rangeZ = m_maxZ - m_minZ;
	
	if (rangeX < 1.0f) rangeX = 1.0f;
	if (rangeZ < 1.0f) rangeZ = 1.0f;
	
	normX = (worldX - m_minX) / rangeX;
	normZ = (worldZ - m_minZ) / rangeZ;
}

void TrackMap::UpdateBounds()
{
	if (m_trackPoints.empty())
	{
		m_minX = m_maxX = m_minZ = m_maxZ = 0;
		return;
	}
	
	m_minX = m_maxX = m_trackPoints[0].x;
	m_minZ = m_maxZ = m_trackPoints[0].z;
	
	for (const auto& point : m_trackPoints)
	{
		if (point.x < m_minX) m_minX = point.x;
		if (point.x > m_maxX) m_maxX = point.x;
		if (point.z < m_minZ) m_minZ = point.z;
		if (point.z > m_maxZ) m_maxZ = point.z;
	}
	
	// Add some padding (5%)
	float padX = (m_maxX - m_minX) * 0.05f;
	float padZ = (m_maxZ - m_minZ) * 0.05f;
	m_minX -= padX;
	m_maxX += padX;
	m_minZ -= padZ;
	m_maxZ += padZ;
}

std::string TrackMap::GetTrackFilePath(const std::string& trackName) const
{
	// Clean track name (remove special characters)
	std::string cleanName = trackName;
	for (char& c : cleanName)
	{
		if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
		{
			c = '_';
		}
	}
	
	return "tracks/" + cleanName + ".csv";
}
