#pragma once

#include "Arduino.h"
#include <string>

#define WIFI_STA 1

class HostIPAddress {
public:
    std::string toString() const { return "192.168.4.1"; }
};

class WiFiClass {
public:
    bool apEnabled = false;
    std::string apSsid;
    int apChannel = 0;
    bool failApStart = false;
    bool failApStop = false;
    bool apOpen = false;
    int apMaxConnections = 0;
    bool mode(int) { host_start_wifi(); return true; }
    bool softAP(const char* ssid, const char* password, int channel, int, int maxConnections) {
        if (failApStart) return false;
        apEnabled = true;
        apSsid = ssid;
        apChannel = channel;
        apOpen = password == nullptr || *password == '\0';
        apMaxConnections = maxConnections;
        return true;
    }
    bool enableAP(bool enabled) {
        if (!enabled && failApStop) return false;
        apEnabled = enabled;
        return true;
    }
    int softAPgetStationNum() { return 0; }
    HostIPAddress softAPIP() const { return {}; }
};

extern WiFiClass WiFi;
