#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <vector>
#include "../Config.h"
#include "../MicExpander.h"

using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
constexpr int portMAX_DELAY = 0;
int16_t capturedLevel = 0;
struct SerialType {
    template<class... T> void printf(const char*, T...) {}
    void println(const char*) {}
} Serial;

esp_err_t i2s_read(i2s_port_t, int16_t* buffer, size_t size, size_t* bytesRead, int) {
    std::fill(buffer, buffer + size / sizeof(int16_t), capturedLevel);
    *bytesRead = size;
    return ESP_OK;
}

class HardwareControls {
public:
    int volume = DEFAULT_VOLUME;
    bool muted = false;
    bool isMicMuted() const { return muted; }
    int getMicVolume() const { return volume; }
    uint8_t getTalkGroup() const { return 2; }
};

class Encoder {
public:
    std::vector<std::vector<int16_t>> frames;
    size_t encodeFrame(int16_t* samples, size_t count, uint8_t* output, size_t) {
        frames.emplace_back(samples, samples + count);
        output[0] = 1;
        return 1;
    }
};

class MeshManager {
public:
    size_t published = 0;
    bool reachable = true;
    bool hasReachablePeers() const { return reachable; }
    void publishMessage(struct_message&) { ++published; }
};

mac_addr DEVICE_MAC = {};
class AudioManager {
public:
    int16_t txAudioBuffer[AUDIO_BUFFER_SAMPLES] = {};
    int16_t monoInputBuffer[OPUS_FRAME_SAMPLES] = {};
    uint8_t opusPacket[OPUS_PACKET_CAPACITY] = {};
    struct_message txMessage = {};
    MicExpander micExpander;
    HardwareControls* controls;
    Encoder enc;
    MeshManager meshManager;

    explicit AudioManager(HardwareControls& c)
        : micExpander(MIC_EXPANDER_OPEN_LEVEL, MIC_EXPANDER_CLOSE_LEVEL,
                      SAMPLE_RATE * MIC_EXPANDER_HOLD_MS / 1000,
                      SAMPLE_RATE * MIC_EXPANDER_ATTACK_MS / 1000,
                      SAMPLE_RATE * MIC_EXPANDER_RELEASE_MS / 1000,
                      MIC_EXPANDER_MIN_GAIN_Q15), controls(&c) {}
    void processTxAudio();
};

#include "mic_expander_tx.inc"

static void capture(AudioManager& manager) {
    for (int i = 0; i < 20; ++i) {
        capturedLevel = 100;
        manager.processTxAudio();
    }
    for (int i = 0; i < 3; ++i) {
        capturedLevel = 1200;
        manager.processTxAudio();
    }
}

int main() {
#if TX_SILENCE_SUPPRESSION_ENABLED
    // Background noise stops being transmitted once the gate has closed; speech resumes it at once.
    HardwareControls controls;
    AudioManager manager(controls);
    capturedLevel = 1200;
    for (int i = 0; i < 3; ++i) manager.processTxAudio();
    assert(manager.meshManager.published == 3);
    capturedLevel = 100;
    for (int i = 0; i < 30; ++i) manager.processTxAudio();
    const size_t atSilence = manager.meshManager.published;
    assert(atSilence > 3 && atSilence < 33);
    for (int i = 0; i < 5; ++i) manager.processTxAudio();
    assert(manager.meshManager.published == atSilence);
    assert(manager.txMessage.sequence == 38);
    capturedLevel = 1200;
    manager.processTxAudio();
    assert(manager.meshManager.published == atSilence + 1);
    assert(manager.txMessage.talkGroup == 2 && manager.txMessage.protocol == AUDIO_PROTOCOL_VERSION);
    return 0;
#endif
    HardwareControls quiet;
    HardwareControls loud;
    loud.volume = DEFAULT_VOLUME * 2;
    AudioManager first(quiet);
    AudioManager second(loud);
    capture(first);
    capture(second);
    assert(first.enc.frames.size() == second.enc.frames.size());
    for (size_t frame = 0; frame < first.enc.frames.size(); ++frame) {
        for (size_t i = 0; i < OPUS_FRAME_SAMPLES; ++i) {
            assert(second.enc.frames[frame][i] == first.enc.frames[frame][i] * 2);
        }
    }
    assert(first.enc.frames[19].back() < 60);
    assert(first.enc.frames.back().back() == 2400);
    assert(first.meshManager.published == 23);
    assert(first.txMessage.talkGroup == 2 && first.txMessage.protocol == AUDIO_PROTOCOL_VERSION);

    quiet.muted = true;
    first.processTxAudio();
    assert(first.meshManager.published == 23);
    assert(first.txMessage.sequence == 23);
    quiet.muted = false;
    capturedLevel = 100;
    first.processTxAudio();
    assert(first.enc.frames.back().front() == 200);
    assert(first.meshManager.published == 24);
    assert(first.txMessage.sequence == 24);
    first.meshManager.reachable = false;
    first.processTxAudio();
    assert(first.enc.frames.size() == 24 && first.meshManager.published == 24);
    assert(first.txMessage.sequence == 25);
    first.meshManager.reachable = true;
    first.processTxAudio();
    assert(first.enc.frames.size() == 25 && first.meshManager.published == 25);
    assert(first.txMessage.sequence == 26);

    HardwareControls minimum;
    minimum.volume = MIN_VOLUME;
    AudioManager silent(minimum);
    capturedLevel = 1200;
    silent.processTxAudio();
    assert(std::all_of(silent.enc.frames.back().begin(), silent.enc.frames.back().end(),
                       [](int16_t sample) { return sample == 0; }));

    HardwareControls maximum;
    maximum.volume = MAX_VOLUME;
    AudioManager atMaximumVolume(maximum);
    capturedLevel = 5000;
    atMaximumVolume.processTxAudio();
    assert(atMaximumVolume.enc.frames.back().back() == 30000);

    HardwareControls loudInput;
    AudioManager saturated(loudInput);
    capturedLevel = 20000;
    saturated.processTxAudio();
    assert(saturated.enc.frames.back().back() == 32767);
}
