#pragma once

#include "driver/adc.h"

typedef enum { ESP_ADC_CAL_VAL_DEFAULT_VREF = 0 } esp_adc_cal_value_t;
typedef struct { int unused; } esp_adc_cal_characteristics_t;

inline esp_adc_cal_value_t esp_adc_cal_characterize(
    adc_unit_t, adc_atten_t, adc_bits_width_t, uint32_t, esp_adc_cal_characteristics_t*) {
    return ESP_ADC_CAL_VAL_DEFAULT_VREF;
}
inline uint32_t esp_adc_cal_raw_to_voltage(uint32_t raw, const esp_adc_cal_characteristics_t*) {
    return raw;
}
