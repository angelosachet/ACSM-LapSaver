#include "stdafx.h"
#include "webhook_listener.h"
#include "logger.h"
#include <sstream>

WebhookListener::WebhookListener(int port)
	: m_port(port), m_serverSocket(INVALID_SOCKET), m_running(false), m_wsaInitialized(true)
{
	// WinSock should already be initialized by other modules
	// Just mark as initialized
	Logger::Info("[WEBHOOK]", "WebhookListener created for port " + std::to_string(port));
}

WebhookListener::~WebhookListener()
{
	Stop();
	// Don't call WSACleanup - other modules may still need it
}

bool WebhookListener::Start()
{
	if (m_running)
	{
		Logger::Warning("[WEBHOOK]", "Webhook listener already running");
		return true;
	}

	if (!m_wsaInitialized)
	{
		Logger::Error("[WEBHOOK]", "WinSock not initialized");
		return false;
	}

	// Create socket
	m_serverSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (m_serverSocket == INVALID_SOCKET)
	{
		Logger::Error("[WEBHOOK]", "Failed to create socket: " + std::to_string(WSAGetLastError()));
		return false;
	}

	// Allow address reuse
	int opt = 1;
	setsockopt(m_serverSocket, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));

	// Bind to port
	sockaddr_in serverAddr;
	serverAddr.sin_family = AF_INET;
	serverAddr.sin_addr.s_addr = INADDR_ANY;
	serverAddr.sin_port = htons(m_port);

	if (bind(m_serverSocket, (sockaddr*)&serverAddr, sizeof(serverAddr)) == SOCKET_ERROR)
	{
		Logger::Error("[WEBHOOK]", "Failed to bind to port " + std::to_string(m_port) + ": " + std::to_string(WSAGetLastError()));
		closesocket(m_serverSocket);
		m_serverSocket = INVALID_SOCKET;
		return false;
	}

	// Listen
	if (listen(m_serverSocket, SOMAXCONN) == SOCKET_ERROR)
	{
		Logger::Error("[WEBHOOK]", "Failed to listen: " + std::to_string(WSAGetLastError()));
		closesocket(m_serverSocket);
		m_serverSocket = INVALID_SOCKET;
		return false;
	}

	m_running = true;
	m_listenerThread = std::thread(&WebhookListener::ListenerThread, this);

	Logger::Success("[WEBHOOK]", "Listening on port " + std::to_string(m_port));
	return true;
}

void WebhookListener::Stop()
{
	m_running = false;

	if (m_serverSocket != INVALID_SOCKET)
	{
		closesocket(m_serverSocket);
		m_serverSocket = INVALID_SOCKET;
	}

	if (m_listenerThread.joinable())
	{
		m_listenerThread.join();
	}

	Logger::Info("[WEBHOOK]", "Webhook listener stopped");
}

void WebhookListener::ListenerThread()
{
	Logger::Info("[WEBHOOK]", "Listener thread started");

	// Set socket to non-blocking for graceful shutdown
	u_long mode = 1;
	ioctlsocket(m_serverSocket, FIONBIO, &mode);

	while (m_running)
	{
		fd_set readSet;
		FD_ZERO(&readSet);
		FD_SET(m_serverSocket, &readSet);

		timeval timeout;
		timeout.tv_sec = 1;
		timeout.tv_usec = 0;

		int selectResult = select(0, &readSet, nullptr, nullptr, &timeout);
		
		if (selectResult > 0 && FD_ISSET(m_serverSocket, &readSet))
		{
			sockaddr_in clientAddr;
			int clientAddrLen = sizeof(clientAddr);
			
			SOCKET clientSocket = accept(m_serverSocket, (sockaddr*)&clientAddr, &clientAddrLen);
			
			if (clientSocket != INVALID_SOCKET)
			{
				// Handle client in same thread (simple approach)
				HandleClient(clientSocket);
				closesocket(clientSocket);
			}
		}
	}

	Logger::Info("[WEBHOOK]", "Listener thread stopped");
}

void WebhookListener::HandleClient(SOCKET clientSocket)
{
	Logger::Info("[WEBHOOK]", "Client connected, receiving data...");
	
	// Set receive timeout
	DWORD timeout = 5000;
	setsockopt(clientSocket, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof(timeout));
	
	// Receive HTTP request
	char buffer[4096];
	int received = recv(clientSocket, buffer, sizeof(buffer) - 1, 0);
	
	if (received <= 0)
	{
		Logger::Error("[WEBHOOK]", "Failed to receive data: " + std::to_string(WSAGetLastError()));
		return;
	}
	
	buffer[received] = '\0';
	std::string request(buffer);
	
	Logger::Info("[WEBHOOK]", "Received " + std::to_string(received) + " bytes");
	Logger::Info("[WEBHOOK]", "Request: " + request.substr(0, 100) + "...");

	// Parse HTTP request
	// Check for POST /autopilot endpoint
	if (request.find("POST /autopilot") != std::string::npos || 
	    request.find("POST /Autopilot") != std::string::npos)
	{
		Logger::Info("[WEBHOOK]", "Received POST /autopilot request");
		
		if (m_autopilotCallback)
		{
			m_autopilotCallback();
			SendResponse(clientSocket, 200, "{\"success\": true, \"message\": \"Autopilot command received\"}");
		}
		else
		{
			Logger::Warning("[WEBHOOK]", "No autopilot callback set");
			SendResponse(clientSocket, 500, "{\"error\": \"No handler configured\"}");
		}
		return;
	}

	// Check for POST /kill endpoint
	if (request.find("POST /kill") != std::string::npos || 
	    request.find("POST /Kill") != std::string::npos)
	{
		Logger::Info("[WEBHOOK]", "Received POST /kill request");
		
		if (m_killCallback)
		{
			m_killCallback();
			SendResponse(clientSocket, 200, "{\"success\": true, \"message\": \"Kill command received\"}");
		}
		else
		{
			Logger::Warning("[WEBHOOK]", "No kill callback set");
			SendResponse(clientSocket, 500, "{\"error\": \"No handler configured\"}");
		}
		return;
	}

	// Check if it's POST /click
	if (request.find("POST /click") == std::string::npos && 
	    request.find("POST /Click") == std::string::npos)
	{
		// Not the endpoint we're looking for
		if (request.find("GET /") != std::string::npos)
		{
			// Health check
			Logger::Info("[WEBHOOK]", "Health check request");
			SendResponse(clientSocket, 200, "{\"status\": \"ok\", \"service\": \"ACLapSaver Webhook\"}");
		}
		else
		{
			Logger::Warning("[WEBHOOK]", "Unknown endpoint");
			SendResponse(clientSocket, 404, "{\"error\": \"Not found\"}");
		}
		return;
	}

	Logger::Info("[WEBHOOK]", "Received POST /click request");

	// Find body (after \r\n\r\n)
	size_t bodyStart = request.find("\r\n\r\n");
	if (bodyStart == std::string::npos)
	{
		SendResponse(clientSocket, 400, "{\"error\": \"Invalid request\"}");
		return;
	}

	std::string body = request.substr(bodyStart + 4);

	// Parse JSON to get code
	std::string code = ParseJsonCode(body);
	
	if (code.empty())
	{
		Logger::Warning("[WEBHOOK]", "No code in request body: " + body);
		SendResponse(clientSocket, 400, "{\"error\": \"Missing code field\"}");
		return;
	}

	Logger::Info("[WEBHOOK]", "Received click command with code: " + code);

	// Call the callback
	if (m_clickCallback)
	{
		m_clickCallback(code);
		SendResponse(clientSocket, 200, "{\"success\": true, \"message\": \"Click command received\"}");
	}
	else
	{
		Logger::Warning("[WEBHOOK]", "No click callback set");
		SendResponse(clientSocket, 500, "{\"error\": \"No handler configured\"}");
	}
}

std::string WebhookListener::ParseJsonCode(const std::string& body)
{
	// Simple JSON parsing for {"code": "value"}
	size_t codePos = body.find("\"code\"");
	if (codePos == std::string::npos)
	{
		return "";
	}

	size_t colonPos = body.find(':', codePos);
	if (colonPos == std::string::npos)
	{
		return "";
	}

	size_t quoteStart = body.find('"', colonPos + 1);
	if (quoteStart == std::string::npos)
	{
		return "";
	}

	size_t quoteEnd = body.find('"', quoteStart + 1);
	if (quoteEnd == std::string::npos)
	{
		return "";
	}

	return body.substr(quoteStart + 1, quoteEnd - quoteStart - 1);
}

void WebhookListener::SendResponse(SOCKET clientSocket, int statusCode, const std::string& body)
{
	std::string statusText;
	switch (statusCode)
	{
		case 200: statusText = "OK"; break;
		case 400: statusText = "Bad Request"; break;
		case 404: statusText = "Not Found"; break;
		case 500: statusText = "Internal Server Error"; break;
		default: statusText = "Unknown"; break;
	}

	std::ostringstream response;
	response << "HTTP/1.1 " << statusCode << " " << statusText << "\r\n"
			 << "Content-Type: application/json\r\n"
			 << "Content-Length: " << body.length() << "\r\n"
			 << "Access-Control-Allow-Origin: *\r\n"
			 << "Connection: close\r\n"
			 << "\r\n"
			 << body;

	std::string responseStr = response.str();
	send(clientSocket, responseStr.c_str(), (int)responseStr.length(), 0);
}
