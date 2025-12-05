#pragma once
#include <string>

struct AppConfig {
    bool wcStatus = false;           // WC_STATUS=ON/OFF
    std::string eventName = "";      // EVENT_NAME=...
};

// Load configuration from config.ini
AppConfig LoadConfig(const std::string& exePath);

// Save configuration to config.ini
void SaveConfig(const std::string& exePath, const AppConfig& config);
