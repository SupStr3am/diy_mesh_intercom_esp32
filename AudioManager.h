#ifndef AUDIOMANAGER_H
#define AUDIOMANAGER_H

#include <Arduino.h>
#include "driver/i2s.h"
#include <Wire.h>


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
constexpr uint32_t SAMPLE_RATE = 44100;
constexpr size_t AUDIO_BUFFER_SAMPLES = 220;
constexpr size_t REDUCED_AUDIO_BUFFER_SAMPLES = AUDIO_BUFFER_SAMPLES / 2;
static_assert((AUDIO_BUFFER_SAMPLES % 2) == 0, "AUDIO_BUFFER_SAMPLES must be even");

class AudioManager {
    private:
        static int16_t audioBuffer[AUDIO_BUFFER_SAMPLES];
        static int16_t reducedAudioBuffer[REDUCED_AUDIO_BUFFER_SAMPLES];
        static int16_t expandedAudioBuffer[AUDIO_BUFFER_SAMPLES];
        uint8_t es8388Read(uint8_t reg);
        bool es8388Write(uint8_t reg, uint8_t value);
        bool initI2S();
        bool initES8388();
        int16_t* reduceAudioPacket(const int16_t *data, size_t &bytes);
        int16_t* expandAudioPacket(const int16_t *data, size_t &bytes);
    public:
        AudioManager();
        void init();
        void playAudio(int16_t *data, size_t size);
        int16_t* recordAudio(size_t &bytesReadOut);
        int16_t* increaseVolume(int16_t *data, size_t bytes);
};

#endif