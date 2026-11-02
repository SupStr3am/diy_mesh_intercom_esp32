#pragma once

#include "Arduino.h"

#define WIFI_IF_STA 0

inline esp_err_t esp_wifi_get_mac(int, uint8_t* mac) {
    host_get_mac(mac);
    return ESP_OK;
}
