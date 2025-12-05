#include "stdafx.h"
#include "button_clicker.h"
#include "logger.h"
#include <fstream>
#include <cmath>
#include <algorithm>
#include <gdiplus.h>

#pragma comment(lib, "gdiplus.lib")

// GDI+ initialization
static ULONG_PTR g_gdiplusToken = 0;
static bool g_gdiplusInitialized = false;

static void InitGdiPlus()
{
	if (!g_gdiplusInitialized)
	{
		Gdiplus::GdiplusStartupInput gdiplusStartupInput;
		Gdiplus::GdiplusStartup(&g_gdiplusToken, &gdiplusStartupInput, NULL);
		g_gdiplusInitialized = true;
	}
}

ButtonClicker::ButtonClicker()
	: m_matchThreshold(0.94f), m_searchDelayMs(10), m_maxSearchTimeMs(10000)
{
	InitGdiPlus();
}

ButtonClicker::~ButtonClicker()
{
}

bool ButtonClicker::LoadButtonImage(const std::string& imagePath)
{
	Logger::Info("[CLICKER]", "Loading button image: " + imagePath);

	// Check file extension
	std::string ext = imagePath.substr(imagePath.find_last_of(".") + 1);
	std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

	bool loaded = false;
	if (ext == "png")
	{
		loaded = LoadPNG(imagePath, m_buttonImage);
	}
	else if (ext == "bmp")
	{
		loaded = LoadBMP(imagePath, m_buttonImage);
	}
	else
	{
		// Try PNG first, then BMP
		loaded = LoadPNG(imagePath + ".png", m_buttonImage);
		if (!loaded)
		{
			loaded = LoadBMP(imagePath + ".bmp", m_buttonImage);
		}
	}

	if (loaded)
	{
		Logger::Success("[CLICKER]", "Loaded button image: " + std::to_string(m_buttonImage.width) + "x" + std::to_string(m_buttonImage.height));
		return true;
	}

	Logger::Error("[CLICKER]", "Failed to load button image: " + imagePath);
	return false;
}

bool ButtonClicker::LoadPNG(const std::string& path, ImageData& outImage)
{
	// Convert to wide string
	int wlen = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, NULL, 0);
	std::wstring wpath(wlen, 0);
	MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wpath[0], wlen);

	Gdiplus::Bitmap* bitmap = new Gdiplus::Bitmap(wpath.c_str());
	if (bitmap->GetLastStatus() != Gdiplus::Ok)
	{
		delete bitmap;
		Logger::Error("[CLICKER]", "Cannot open PNG file: " + path);
		return false;
	}

	outImage.width = bitmap->GetWidth();
	outImage.height = bitmap->GetHeight();
	outImage.channels = 3;
	outImage.pixels.resize(outImage.width * outImage.height * 3);

	for (int y = 0; y < outImage.height; y++)
	{
		for (int x = 0; x < outImage.width; x++)
		{
			Gdiplus::Color color;
			bitmap->GetPixel(x, y, &color);

			int idx = (y * outImage.width + x) * 3;
			outImage.pixels[idx + 0] = color.GetR();
			outImage.pixels[idx + 1] = color.GetG();
			outImage.pixels[idx + 2] = color.GetB();
		}
	}

	delete bitmap;
	Logger::Info("[CLICKER]", "Loaded PNG: " + std::to_string(outImage.width) + "x" + std::to_string(outImage.height));
	return true;
}

bool ButtonClicker::LoadBMP(const std::string& path, ImageData& outImage)
{
	std::ifstream file(path, std::ios::binary);
	if (!file.is_open())
	{
		Logger::Error("[CLICKER]", "Cannot open file: " + path);
		return false;
	}

	// Read BMP header
	unsigned char header[54];
	file.read(reinterpret_cast<char*>(header), 54);

	if (header[0] != 'B' || header[1] != 'M')
	{
		Logger::Error("[CLICKER]", "Not a BMP file: " + path);
		return false;
	}

	// Extract image info from header
	int dataOffset = *(int*)&header[10];
	int width = *(int*)&header[18];
	int height = *(int*)&header[22];
	int bitsPerPixel = *(short*)&header[28];

	if (bitsPerPixel != 24 && bitsPerPixel != 32)
	{
		Logger::Error("[CLICKER]", "Unsupported BMP format (need 24 or 32 bit): " + std::to_string(bitsPerPixel));
		return false;
	}

	outImage.width = width;
	outImage.height = abs(height);
	outImage.channels = bitsPerPixel / 8;

	// Calculate row size (padded to 4 bytes)
	int rowSize = ((width * outImage.channels + 3) / 4) * 4;

	// Read pixel data
	file.seekg(dataOffset, std::ios::beg);
	
	std::vector<unsigned char> rawData(rowSize * outImage.height);
	file.read(reinterpret_cast<char*>(rawData.data()), rawData.size());

	// Convert to RGB (BMP is BGR and bottom-up)
	outImage.pixels.resize(outImage.width * outImage.height * 3);

	bool bottomUp = (height > 0);

	for (int y = 0; y < outImage.height; y++)
	{
		int srcY = bottomUp ? (outImage.height - 1 - y) : y;
		
		for (int x = 0; x < outImage.width; x++)
		{
			int srcIdx = srcY * rowSize + x * outImage.channels;
			int dstIdx = (y * outImage.width + x) * 3;

			// BGR to RGB
			outImage.pixels[dstIdx + 0] = rawData[srcIdx + 2]; // R
			outImage.pixels[dstIdx + 1] = rawData[srcIdx + 1]; // G
			outImage.pixels[dstIdx + 2] = rawData[srcIdx + 0]; // B
		}
	}

	outImage.channels = 3;
	return true;
}

ImageData ButtonClicker::CaptureScreen()
{
	ImageData screen;

	// Get screen dimensions
	int screenWidth = GetSystemMetrics(SM_CXSCREEN);
	int screenHeight = GetSystemMetrics(SM_CYSCREEN);

	// Create device contexts
	HDC hdcScreen = GetDC(NULL);
	HDC hdcMem = CreateCompatibleDC(hdcScreen);

	// Create bitmap
	HBITMAP hBitmap = CreateCompatibleBitmap(hdcScreen, screenWidth, screenHeight);
	HGDIOBJ hOldBitmap = SelectObject(hdcMem, hBitmap);

	// Copy screen to bitmap
	BitBlt(hdcMem, 0, 0, screenWidth, screenHeight, hdcScreen, 0, 0, SRCCOPY);

	// Get bitmap info
	BITMAPINFOHEADER bi;
	bi.biSize = sizeof(BITMAPINFOHEADER);
	bi.biWidth = screenWidth;
	bi.biHeight = -screenHeight; // Negative for top-down
	bi.biPlanes = 1;
	bi.biBitCount = 24;
	bi.biCompression = BI_RGB;
	bi.biSizeImage = 0;
	bi.biXPelsPerMeter = 0;
	bi.biYPelsPerMeter = 0;
	bi.biClrUsed = 0;
	bi.biClrImportant = 0;

	// Calculate row size
	int rowSize = ((screenWidth * 3 + 3) / 4) * 4;

	// Allocate buffer
	std::vector<unsigned char> rawData(rowSize * screenHeight);

	// Get bitmap data
	GetDIBits(hdcMem, hBitmap, 0, screenHeight, rawData.data(), (BITMAPINFO*)&bi, DIB_RGB_COLORS);

	// Convert to RGB format
	screen.width = screenWidth;
	screen.height = screenHeight;
	screen.channels = 3;
	screen.pixels.resize(screenWidth * screenHeight * 3);

	for (int y = 0; y < screenHeight; y++)
	{
		for (int x = 0; x < screenWidth; x++)
		{
			int srcIdx = y * rowSize + x * 3;
			int dstIdx = (y * screenWidth + x) * 3;

			// BGR to RGB
			screen.pixels[dstIdx + 0] = rawData[srcIdx + 2]; // R
			screen.pixels[dstIdx + 1] = rawData[srcIdx + 1]; // G
			screen.pixels[dstIdx + 2] = rawData[srcIdx + 0]; // B
		}
	}

	// Cleanup
	SelectObject(hdcMem, hOldBitmap);
	DeleteObject(hBitmap);
	DeleteDC(hdcMem);
	ReleaseDC(NULL, hdcScreen);

	return screen;
}

float ButtonClicker::CalculateSimilarity(const ImageData& screen, int startX, int startY,
										 const ImageData& templ)
{
	if (startX + templ.width > screen.width || startY + templ.height > screen.height)
	{
		return 0.0f;
	}

	long long totalDiff = 0;
	int pixelCount = templ.width * templ.height * 3;
	
	// Early exit threshold - if we exceed this, no point continuing
	long long maxAllowedDiff = (long long)(pixelCount * 255 * (1.0f - m_matchThreshold * 0.9f));

	for (int y = 0; y < templ.height; y++)
	{
		for (int x = 0; x < templ.width; x++)
		{
			int screenIdx = ((startY + y) * screen.width + (startX + x)) * 3;
			int templIdx = (y * templ.width + x) * 3;

			for (int c = 0; c < 3; c++)
			{
				int diff = abs((int)screen.pixels[screenIdx + c] - (int)templ.pixels[templIdx + c]);
				totalDiff += diff;
			}
		}
		
		// Early exit if already too different
		if (totalDiff > maxAllowedDiff)
		{
			return 0.0f;
		}
	}

	// Calculate similarity (0 to 1)
	float avgDiff = (float)totalDiff / pixelCount;
	float similarity = 1.0f - (avgDiff / 255.0f);

	return similarity;
}

ScreenPoint ButtonClicker::TemplateMatch(const ImageData& screen, const ImageData& templ)
{
	ScreenPoint bestMatch;
	float bestSimilarity = 0.0f;

	// Use smaller step for more accurate search (step of 1 pixel)
	int stepX = 1;
	int stepY = 1;
	
	// For large images, use initial coarse search
	bool useCoarseSearch = (screen.width * screen.height > 1000000);
	
	if (useCoarseSearch)
	{
		stepX = (std::max)(1, templ.width / 3);
		stepY = (std::max)(1, templ.height / 3);
	}

	// Search the screen
	for (int y = 0; y <= screen.height - templ.height; y += stepY)
	{
		for (int x = 0; x <= screen.width - templ.width; x += stepX)
		{
			float similarity = CalculateSimilarity(screen, x, y, templ);

			if (similarity > bestSimilarity)
			{
				bestSimilarity = similarity;
				bestMatch.x = x;
				bestMatch.y = y;
				
				// If we found a very good match, do fine search immediately
				if (similarity >= m_matchThreshold)
				{
					// Found it! Do pixel-perfect refinement
					int fineStartX = (std::max)(0, x - stepX);
					int fineStartY = (std::max)(0, y - stepY);
					int fineEndX = (std::min)(screen.width - templ.width, x + stepX);
					int fineEndY = (std::min)(screen.height - templ.height, y + stepY);

					for (int fy = fineStartY; fy <= fineEndY; fy++)
					{
						for (int fx = fineStartX; fx <= fineEndX; fx++)
						{
							float fineSim = CalculateSimilarity(screen, fx, fy, templ);
							if (fineSim > bestSimilarity)
							{
								bestSimilarity = fineSim;
								bestMatch.x = fx;
								bestMatch.y = fy;
							}
						}
					}
					
					Logger::Info("[CLICKER]", "Found match! Similarity: " + std::to_string(bestSimilarity) + 
								 " at (" + std::to_string(bestMatch.x) + ", " + std::to_string(bestMatch.y) + ")");
					
					bestMatch.found = true;
					bestMatch.x += templ.width / 2;
					bestMatch.y += templ.height / 2;
					return bestMatch;
				}
			}
		}
	}

	// If coarse search found something promising, do fine search
	if (useCoarseSearch && bestSimilarity > m_matchThreshold * 0.85f)
	{
		int searchRadius = (std::max)(stepX, stepY) + 2;
		int fineStartX = (std::max)(0, bestMatch.x - searchRadius);
		int fineStartY = (std::max)(0, bestMatch.y - searchRadius);
		int fineEndX = (std::min)(screen.width - templ.width, bestMatch.x + searchRadius);
		int fineEndY = (std::min)(screen.height - templ.height, bestMatch.y + searchRadius);

		for (int y = fineStartY; y <= fineEndY; y++)
		{
			for (int x = fineStartX; x <= fineEndX; x++)
			{
				float similarity = CalculateSimilarity(screen, x, y, templ);

				if (similarity > bestSimilarity)
				{
					bestSimilarity = similarity;
					bestMatch.x = x;
					bestMatch.y = y;
				}
			}
		}
	}

	Logger::Info("[CLICKER]", "Best match similarity: " + std::to_string(bestSimilarity) + 
				 " at (" + std::to_string(bestMatch.x) + ", " + std::to_string(bestMatch.y) + ")");

	if (bestSimilarity >= m_matchThreshold)
	{
		bestMatch.found = true;
		// Return center of the matched region
		bestMatch.x += templ.width / 2;
		bestMatch.y += templ.height / 2;
	}

	return bestMatch;
}

ScreenPoint ButtonClicker::FindButton()
{
	if (!IsImageLoaded())
	{
		Logger::Error("[CLICKER]", "No button image loaded");
		return ScreenPoint();
	}

	Logger::Info("[CLICKER]", "Capturing screen...");
	ImageData screen = CaptureScreen();

	if (screen.width == 0 || screen.height == 0)
	{
		Logger::Error("[CLICKER]", "Failed to capture screen");
		return ScreenPoint();
	}

	Logger::Info("[CLICKER]", "Searching for button on screen " + 
				 std::to_string(screen.width) + "x" + std::to_string(screen.height) + "...");

	return TemplateMatch(screen, m_buttonImage);
}

void ButtonClicker::ClickAt(int x, int y)
{
	Logger::Info("[CLICKER]", "Clicking at (" + std::to_string(x) + ", " + std::to_string(y) + ")");

	// Get screen dimensions for absolute coordinates
	int screenWidth = GetSystemMetrics(SM_CXSCREEN);
	int screenHeight = GetSystemMetrics(SM_CYSCREEN);

	// Convert to absolute coordinates (0-65535 range)
	int absX = (x * 65535) / screenWidth;
	int absY = (y * 65535) / screenHeight;

	Logger::Info("[CLICKER]", "Absolute coords: (" + std::to_string(absX) + ", " + std::to_string(absY) + ")");

	// Simulate mouse move and click with absolute coordinates
	INPUT input[3] = {};

	// Move mouse to position
	input[0].type = INPUT_MOUSE;
	input[0].mi.dx = absX;
	input[0].mi.dy = absY;
	input[0].mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;

	// Mouse down
	input[1].type = INPUT_MOUSE;
	input[1].mi.dx = absX;
	input[1].mi.dy = absY;
	input[1].mi.dwFlags = MOUSEEVENTF_LEFTDOWN | MOUSEEVENTF_ABSOLUTE;

	// Mouse up
	input[2].type = INPUT_MOUSE;
	input[2].mi.dx = absX;
	input[2].mi.dy = absY;
	input[2].mi.dwFlags = MOUSEEVENTF_LEFTUP | MOUSEEVENTF_ABSOLUTE;

	UINT sent = SendInput(3, input, sizeof(INPUT));
	
	if (sent == 3)
	{
		Logger::Success("[CLICKER]", "Click sent successfully (" + std::to_string(sent) + " events)");
	}
	else
	{
		DWORD err = GetLastError();
		Logger::Error("[CLICKER]", "SendInput failed! Sent: " + std::to_string(sent) + ", Error: " + std::to_string(err));
	}
}

void ButtonClicker::MoveTo(int x, int y)
{
	Logger::Info("[CLICKER]", "Moving mouse to (" + std::to_string(x) + ", " + std::to_string(y) + ")");

	// Get screen dimensions for absolute coordinates
	int screenWidth = GetSystemMetrics(SM_CXSCREEN);
	int screenHeight = GetSystemMetrics(SM_CYSCREEN);

	// Convert to absolute coordinates (0-65535 range)
	int absX = (x * 65535) / screenWidth;
	int absY = (y * 65535) / screenHeight;

	// Move mouse to position
	INPUT input = {};
	input.type = INPUT_MOUSE;
	input.mi.dx = absX;
	input.mi.dy = absY;
	input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;

	SendInput(1, &input, sizeof(INPUT));
}

bool ButtonClicker::FindAndClick()
{
	if (!IsImageLoaded())
	{
		Logger::Error("[CLICKER]", "No button image loaded");
		return false;
	}

	auto startTime = std::chrono::steady_clock::now();

	while (true)
	{
		// Only check timeout if m_maxSearchTimeMs > 0 (0 = infinite)
		if (m_maxSearchTimeMs > 0)
		{
			auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::steady_clock::now() - startTime).count();

			if (elapsed >= m_maxSearchTimeMs)
			{
				Logger::Warning("[CLICKER]", "Button not found within " + std::to_string(m_maxSearchTimeMs) + "ms");
				return false;
			}
		}

		ScreenPoint pos = FindButton();

		if (pos.found)
		{
			Logger::Success("[CLICKER]", "Button found at (" + std::to_string(pos.x) + ", " + std::to_string(pos.y) + ")");
			ClickAt(pos.x, pos.y);
			
			// Move mouse to x:1000 y:0 after clicking
			Sleep(50);
			MoveTo(1000, 0);
			
			return true;
		}

		Sleep(m_searchDelayMs);
	}

	return false;
}
