#pragma once

#include <string>
#include <vector>
#include <thread>
#include <atomic>

struct ScreenPoint
{
	int x;
	int y;
	bool found;

	ScreenPoint() : x(0), y(0), found(false) {}
	ScreenPoint(int px, int py) : x(px), y(py), found(true) {}
};

struct ImageData
{
	std::vector<unsigned char> pixels;
	int width;
	int height;
	int channels;

	ImageData() : width(0), height(0), channels(0) {}
};

class ButtonClicker
{
public:
	ButtonClicker();
	~ButtonClicker();

	// Set the button image to search for
	bool LoadButtonImage(const std::string& imagePath);

	// Search for button and click it
	// Returns true if button was found and clicked
	bool FindAndClick();

	// Search for button on screen
	// Returns position if found
	ScreenPoint FindButton();

	// Click at specific screen position
	void ClickAt(int x, int y);

	// Move mouse to specific screen position
	void MoveTo(int x, int y);

	// Check if button image is loaded
	bool IsImageLoaded() const { return m_buttonImage.width > 0; }

	// Set search parameters
	void SetMatchThreshold(float threshold) { m_matchThreshold = threshold; }
	void SetSearchDelay(int delayMs) { m_searchDelayMs = delayMs; }
	void SetMaxSearchTime(int maxMs) { m_maxSearchTimeMs = maxMs; }

private:
	// Capture entire screen
	ImageData CaptureScreen();

	// Load BMP image from file
	bool LoadBMP(const std::string& path, ImageData& outImage);

	// Load PNG image from file
	bool LoadPNG(const std::string& path, ImageData& outImage);

	// Simple template matching
	ScreenPoint TemplateMatch(const ImageData& screen, const ImageData& templ);

	// Calculate similarity between two pixel regions
	float CalculateSimilarity(const ImageData& screen, int startX, int startY,
							  const ImageData& templ);

	ImageData m_buttonImage;
	float m_matchThreshold;
	int m_searchDelayMs;
	int m_maxSearchTimeMs;
};
