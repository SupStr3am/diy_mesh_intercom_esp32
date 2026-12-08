#ifndef RXOPUSDECODER_H
#define RXOPUSDECODER_H

#include <stddef.h>
#include <stdint.h>

// Thin wrapper around libopus's decoder. Unlike PCMFlowOpus::OpusDecoder it
// carries no internal 11.5 KB PCM buffer, so each remote talker costs only the
// libopus decoder state.
class RxOpusDecoder {
    public:
        RxOpusDecoder() = default;
        ~RxOpusDecoder();
        RxOpusDecoder(const RxOpusDecoder&) = delete;
        RxOpusDecoder& operator=(const RxOpusDecoder&) = delete;

        bool begin(uint32_t sampleRate, uint8_t channels);
        // packet == nullptr && packetBytes == 0 performs packet loss concealment.
        size_t decodePacket(const uint8_t* packet, size_t packetBytes, int16_t* pcm, size_t maxFrames);

    private:
        void* decoder = nullptr;
};

#endif
