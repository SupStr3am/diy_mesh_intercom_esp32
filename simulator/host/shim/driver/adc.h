#pragma once

#include "Arduino.h"

typedef enum { ADC2_CHANNEL_2 = 2 } adc2_channel_t;
typedef enum { ADC_UNIT_2 = 2 } adc_unit_t;
typedef enum { ADC_ATTEN_DB_11 = 3 } adc_atten_t;
typedef enum { ADC_WIDTH_BIT_12 = 3 } adc_bits_width_t;

inline esp_err_t adc2_config_channel_atten(adc2_channel_t, adc_atten_t) { return ESP_OK; }
inline esp_err_t adc2_get_raw(adc2_channel_t, adc_bits_width_t, int* raw) {
    if (host_wifi_started()) return ESP_FAIL;
    // The simulator carries millivolts through the raw value without modeling ADC hardware.
    *raw = static_cast<int>(host_adc_millivolts(2));
    return ESP_OK;
}
