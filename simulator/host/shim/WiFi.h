#pragma once

#include "Arduino.h"

#define WIFI_STA 1

class WiFiClass {
public:
    bool mode(int) { host_start_wifi(); return true; }
};

extern WiFiClass WiFi;
