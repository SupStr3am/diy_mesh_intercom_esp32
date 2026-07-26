#include "driver/i2s.h"
#include <Wire.h>

#ifndef CONFIG_H
#define CONFIG_H

// ============================================================
// HARDWARE CONFIGURATION
// ============================================================
// I2C
constexpr int PIN_SDA = 21;
constexpr int PIN_SCL = 22;
// I2S
constexpr int PIN_MCLK = 0;
constexpr int PIN_BCLK = 18;
constexpr int PIN_LRCLK = 25;
// ESP32 -> ES8388
constexpr int PIN_I2S_OUT = 26;
// ES8388 -> ESP32
constexpr int PIN_I2S_IN = 33;

// ============================================================
// AUDIO CONFIGURATION
// ============================================================
constexpr uint8_t ES8388_ADDRESS = 0x10;
constexpr i2s_port_t I2S_PORT = I2S_NUM_0;
constexpr uint32_t SAMPLE_RATE = 22000;
constexpr size_t AUDIO_BUFFER_SAMPLES = 440;

constexpr size_t OUTPUT_AUDIO_BUFFER_SIZE = 4;

constexpr size_t VOLUME_INCREASE_FACTOR = 2;

#endif