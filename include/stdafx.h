#pragma once

#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601  // Windows 7 or later
#endif

// WinSock must be included BEFORE windows.h
#include <WinSock2.h>
#include <WS2tcpip.h>
#include <windows.h>

// DirectX 11
#include <d3d11.h>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "d3d11.lib")

#include <iostream>
#include <string>
#include <vector>
#include <map>
#include <memory>
#include <thread>
#include <atomic>
#include <queue>
#include <mutex>
#include <sstream>
#include <iomanip>
#include <ctime>
#include <chrono>
