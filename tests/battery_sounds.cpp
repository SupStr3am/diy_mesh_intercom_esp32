#include <algorithm>
#include <cassert>
#include <cstring>
#include "Config.h"
#include "SoundEffects.h"

static int32_t output[OPUS_FRAME_SAMPLES];

static size_t mix() {
    std::fill(output, output + OPUS_FRAME_SAMPLES, 0);
    return SoundEffects::mix(output, OPUS_FRAME_SAMPLES);
}

static void finish() {
    while (mix() != 0) {}
}

int main() {
    using SoundEffects::Effect;
    int32_t batteryFrames[4][OPUS_FRAME_SAMPLES];
    SoundEffects::play(Effect::BatteryWarning);
    for (int i = 0; i < 4; ++i) {
        assert(mix() == OPUS_FRAME_SAMPLES);
        memcpy(batteryFrames[i], output, sizeof(output));
    }
    assert(mix() == 0);

    SoundEffects::play(Effect::Mute);
    assert(mix() == OPUS_FRAME_SAMPLES);
    int32_t expectedMute[OPUS_FRAME_SAMPLES];
    memcpy(expectedMute, output, sizeof(output));
    finish();

    SoundEffects::play(Effect::Unmute);
    assert(mix() == OPUS_FRAME_SAMPLES);
    int32_t expectedUnmute[OPUS_FRAME_SAMPLES];
    memcpy(expectedUnmute, output, sizeof(output));
    finish();

    SoundEffects::play(Effect::Startup);
    assert(mix() == OPUS_FRAME_SAMPLES);
    SoundEffects::play(Effect::Mute);
    SoundEffects::play(Effect::Unmute);
    assert(mix() == OPUS_FRAME_SAMPLES);
    assert(memcmp(expectedUnmute, output, sizeof(output)) == 0);
    finish();

    SoundEffects::play(Effect::Startup);
    assert(mix() == OPUS_FRAME_SAMPLES);
    assert(mix() == OPUS_FRAME_SAMPLES);
    int32_t expectedStartup[OPUS_FRAME_SAMPLES];
    memcpy(expectedStartup, output, sizeof(output));
    finish();

    SoundEffects::play(Effect::Startup);
    assert(mix() == OPUS_FRAME_SAMPLES);
    SoundEffects::play(Effect::BatteryWarning);
    assert(mix() == OPUS_FRAME_SAMPLES);
    assert(memcmp(expectedStartup, output, sizeof(output)) == 0);
    for (int i = 0; i < 7; ++i) assert(mix() == OPUS_FRAME_SAMPLES);
    assert(mix() == OPUS_FRAME_SAMPLES / 2);

    assert(mix() == OPUS_FRAME_SAMPLES);
    assert(memcmp(batteryFrames[0], output, sizeof(output)) == 0);
    SoundEffects::play(Effect::Mute);
    for (int i = 1; i < 4; ++i) {
        assert(mix() == OPUS_FRAME_SAMPLES);
        assert(memcmp(batteryFrames[i], output, sizeof(output)) == 0);
    }
    assert(mix() == OPUS_FRAME_SAMPLES);
    assert(memcmp(expectedMute, output, sizeof(output)) == 0);
    finish();
}
