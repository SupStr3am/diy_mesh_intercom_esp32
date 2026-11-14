// Stand-in for the PCMFlowOpus library. It is NOT Opus: audio is decimated by 8
// and mu-law compressed (120 bytes per 40 ms frame), which keeps the packet
// format, sizes and timing identical to the firmware while staying dependency free.
#pragma once

#include "Arduino.h"

struct PCMFormat {
    uint32_t sampleRate;
    uint8_t channels;
    uint8_t bitsPerSample;
};

enum class OpusApplication { Audio, Voip, LowDelay };

class OpusEncoder {
public:
    bool begin(const PCMFormat&, OpusApplication, int) { return true; }
    void setFrameDuration(int) {}
    void setComplexity(int) {}
    size_t encodeFrame(const int16_t* pcm, size_t frames, uint8_t* out, size_t capacity);
};

class OpusDecoder {
public:
    OpusDecoder() = default;
    OpusDecoder(const OpusDecoder&) = delete;
    OpusDecoder& operator=(const OpusDecoder&) = delete;

    bool begin(const PCMFormat&) { return host_decoder_init_allowed(); }
    void end() {}
    size_t decodePacket(const uint8_t* packet, size_t packetBytes, int16_t* pcm, size_t maxFrames);

private:
    int16_t lastSample = 0;
};
