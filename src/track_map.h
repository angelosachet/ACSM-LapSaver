#pragma once

#include <string>
#include <vector>
#include <mutex>

struct TrackPoint
{
	float x;
	float z;
	float normalizedPos;  // 0.0 to 1.0
};

class TrackMap
{
public:
	TrackMap();
	~TrackMap();

	// Recording
	void StartRecording(const std::string& trackName);
	void StopRecording();
	bool IsRecording() const { return m_isRecording; }
	void AddPoint(float x, float z, float normalizedPos);

	// Loading/Saving
	bool LoadTrack(const std::string& trackName);
	bool SaveTrack();
	bool HasTrackData() const { return !m_trackPoints.empty(); }

	// Data access
	std::string GetTrackName() const { return m_trackName; }
	std::vector<TrackPoint> GetTrackPoints() const;
	
	// Get bounds for rendering
	void GetBounds(float& minX, float& maxX, float& minZ, float& maxZ) const;

	// Convert world coords to normalized (0-1) for rendering
	void WorldToNormalized(float worldX, float worldZ, float& normX, float& normZ) const;

private:
	std::string m_trackName;
	std::vector<TrackPoint> m_trackPoints;
	std::mutex m_mutex;
	bool m_isRecording;
	float m_lastRecordedPos;
	
	// Bounds
	float m_minX, m_maxX, m_minZ, m_maxZ;
	
	void UpdateBounds();
	std::string GetTrackFilePath(const std::string& trackName) const;
};
