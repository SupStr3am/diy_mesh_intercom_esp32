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
constexpr uint32_t SAMPLE_RATE = 22000;
constexpr size_t AUDIO_BUFFER_SAMPLES = 440;
class AudioManager {
    private:
        static int16_t inputAudioBuffer[AUDIO_BUFFER_SAMPLES];
        static int16_t reducedAudioBuffer[AUDIO_BUFFER_SAMPLES / 2];
        static uint8_t compressedAudioBuffer[AUDIO_BUFFER_SAMPLES / 2];
        static int16_t decompressedAudioBuffer[AUDIO_BUFFER_SAMPLES / 2];
        static int16_t expandedAudioBuffer[AUDIO_BUFFER_SAMPLES];
        uint8_t es8388Read(uint8_t reg);
        bool es8388Write(uint8_t reg, uint8_t value);
        bool initI2S();
        bool initES8388();
        int16_t* reduceAudioPacket(const int16_t *data, size_t &bytes);
        int16_t* expandAudioPacket(const int16_t *data, size_t &bytes);
        uint8_t linear_to_alaw(int16_t pcm_val);
        uint8_t* compress_audio_to_8bit(const int16_t* data, size_t &bytes);
        int16_t alaw_to_linear(uint8_t alaw_val);
        int16_t* decompress_audio_from_8bit(const uint8_t* data, size_t &bytes);
    public:
        AudioManager();
        void init();
        size_t playAudio(const uint8_t *data, size_t bytes);
        uint8_t* recordAudio(size_t &bytesRead);
        int16_t* increaseVolume(int16_t *data, size_t bytes);
        void addtoOutputBuffer(const uint8_t *data, size_t bytes);
        void getfromOutputBuffer(uint8_t *data, size_t bytes);
        static uint8_t outputAudioBuffer[AUDIO_BUFFER_SAMPLES * 2];
        static size_t getAudioBufferSamples() { return AUDIO_BUFFER_SAMPLES; }
};

#endif