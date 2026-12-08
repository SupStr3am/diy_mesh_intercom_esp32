#include "RxOpusDecoder.h"

// This file must not include PCMFlowOpus.h: its OpusDecoder class would clash
// with libopus's typedef of the same name.
extern "C" {
#include "external/opus/include/opus.h"
}

RxOpusDecoder::~RxOpusDecoder() {
    if (decoder != nullptr) {
        opus_decoder_destroy(static_cast<OpusDecoder*>(decoder));
    }
}

bool RxOpusDecoder::begin(uint32_t sampleRate, uint8_t channels) {
    if (decoder != nullptr) {
        opus_decoder_destroy(static_cast<OpusDecoder*>(decoder));
        decoder = nullptr;
    }
    int err = OPUS_OK;
    OpusDecoder* created = opus_decoder_create(static_cast<opus_int32>(sampleRate), channels, &err);
    if (created == nullptr || err != OPUS_OK) {
        return false;
    }
    decoder = created;
    return true;
}

size_t RxOpusDecoder::decodePacket(const uint8_t* packet, size_t packetBytes, int16_t* pcm, size_t maxFrames) {
    if (decoder == nullptr) {
        return 0;
    }
    const opus_int32 frames = opus_decode(static_cast<OpusDecoder*>(decoder), packet,
                                          static_cast<opus_int32>(packetBytes), pcm,
                                          static_cast<int>(maxFrames), 0);
    return frames < 0 ? 0 : static_cast<size_t>(frames);
}
