#include "config.h"
#include <fstream>
#include <sstream>
#include <algorithm>
#include <windows.h>

static std::string Trim(const std::string& str) {
    size_t first = str.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    size_t last = str.find_last_not_of(" \t\r\n");
    return str.substr(first, last - first + 1);
}

static std::string ToUpper(const std::string& str) {
    std::string result = str;
    std::transform(result.begin(), result.end(), result.begin(), ::toupper);
    return result;
}

static std::wstring GetConfigPath() {
    // Get the directory where the executable is located
    wchar_t exePath[MAX_PATH];
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    
    // Find last backslash and replace filename with config.ini
    std::wstring path(exePath);
    size_t lastSlash = path.find_last_of(L"\\/");
    if (lastSlash != std::wstring::npos) {
        path = path.substr(0, lastSlash + 1);
    }
    return path + L"config.ini";
}

AppConfig LoadConfig(const std::string& exePath) {
    (void)exePath; // Not used anymore
    AppConfig config;
    std::wstring configPath = GetConfigPath();
    
    // Use wide char file stream for Unicode paths
    std::ifstream file;
    file.open(configPath);
    if (!file.is_open()) {
        // Create default config file if it doesn't exist
        SaveConfig(exePath, config);
        return config;
    }
    
    std::string line;
    while (std::getline(file, line)) {
        // Skip comments and empty lines
        line = Trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#') {
            continue;
        }
        
        // Find '=' separator
        size_t eqPos = line.find('=');
        if (eqPos == std::string::npos) {
            continue;
        }
        
        std::string key = Trim(line.substr(0, eqPos));
        std::string value = Trim(line.substr(eqPos + 1));
        
        if (ToUpper(key) == "WC_STATUS") {
            config.wcStatus = (ToUpper(value) == "ON");
        }
        else if (ToUpper(key) == "EVENT_NAME") {
            config.eventName = value;
        }
    }
    
    file.close();
    return config;
}

void SaveConfig(const std::string& exePath, const AppConfig& config) {
    (void)exePath; // Not used anymore
    std::wstring configPath = GetConfigPath();
    
    // Use wide char for Unicode paths
    std::ofstream file;
    file.open(configPath);
    if (!file.is_open()) {
        return;
    }
    
    file << "; ACLapSaver Configuration File\n";
    file << "; WC_STATUS: ON = WebSocket connected on startup, OFF = disconnected\n";
    file << "; EVENT_NAME: Name of the event for WebSocket transmission\n";
    file << "\n";
    file << "WC_STATUS=" << (config.wcStatus ? "ON" : "OFF") << "\n";
    file << "EVENT_NAME=" << config.eventName << "\n";
    
    file.close();
}
