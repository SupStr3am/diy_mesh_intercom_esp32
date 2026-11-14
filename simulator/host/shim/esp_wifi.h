#pragma once

#include "Arduino.h"

#define WIFI_IF_STA 0
typedef enum { WIFI_SECOND_CHAN_NONE = 0 } wifi_second_chan_t;
inline uint8_t host_wifi_channel = 1;
inline esp_err_t esp_wifi_get_channel(uint8_t* channel, wifi_second_chan_t* secondary) {
    *channel = host_wifi_channel;
    *secondary = WIFI_SECOND_CHAN_NONE;
    return ESP_OK;
}
inline esp_err_t esp_wifi_set_channel(uint8_t channel, wifi_second_chan_t) {
    host_wifi_channel = channel;
    return ESP_OK;
}

inline esp_err_t esp_wifi_get_mac(int, uint8_t* mac) {
    host_get_mac(mac);
    return ESP_OK;
}
