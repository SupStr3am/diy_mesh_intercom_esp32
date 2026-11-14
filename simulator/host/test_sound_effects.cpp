#include "SoundEffects.h"
#include "Config.h"
#include <cassert>

static int risingCrossings(const int32_t* samples, size_t begin, size_t end) {
    int count = 0;
    for (size_t i = begin + 1; i < end; ++i) {
        if (samples[i - 1] <= 0 && samples[i] > 0) ++count;
    }
    return count;
}

static void checkMutePitch(SoundEffects::Effect effect, int first, int second) {
    constexpr size_t firstSamples = SAMPLE_RATE * 70 / 1000;
    constexpr size_t totalSamples = SAMPLE_RATE * 160 / 1000;
    constexpr size_t fadeSamples = SAMPLE_RATE / 200;
    int32_t samples[totalSamples] = {};
    SoundEffects::play(effect);
    assert(SoundEffects::mix(samples, totalSamples) == totalSamples);
    const int firstCrossings = risingCrossings(samples, fadeSamples, firstSamples - fadeSamples);
    const int secondCrossings = risingCrossings(samples, firstSamples + fadeSamples, totalSamples - fadeSamples);
    const int expectedFirst = first * 60 / 1000;
    const int expectedSecond = second * 80 / 1000;
    assert(firstCrossings >= expectedFirst - 1 && firstCrossings <= expectedFirst + 2);
    assert(secondCrossings >= expectedSecond - 1 && secondCrossings <= expectedSecond + 2);
}

int main() {
    checkMutePitch(SoundEffects::Effect::Mute, 370, 247);
    checkMutePitch(SoundEffects::Effect::Unmute, 247, 370);
    constexpr size_t startupSamples = SAMPLE_RATE * 380 / 1000;
    constexpr size_t startupFirst = SAMPLE_RATE * 110 / 1000;
    constexpr size_t startupSecond = SAMPLE_RATE * 220 / 1000;
    constexpr size_t fadeSamples = SAMPLE_RATE / 200;
    int32_t startup[startupSamples] = {};
    SoundEffects::play(SoundEffects::Effect::Startup);
    assert(SoundEffects::mix(startup, startupSamples) == startupSamples);
    const int first = risingCrossings(startup, fadeSamples, startupFirst - fadeSamples);
    const int second = risingCrossings(startup, startupFirst + fadeSamples, startupSecond - fadeSamples);
    const int third = risingCrossings(startup, startupSecond + fadeSamples, startupSamples - fadeSamples);
    assert(first >= 25 && first <= 27);
    assert(second >= 32 && second <= 34);
    assert(third >= 58 && third <= 60);
    int32_t mixed[OPUS_FRAME_SAMPLES];
    int32_t isolated[OPUS_FRAME_SAMPLES];
    for (size_t i = 0; i < OPUS_FRAME_SAMPLES; ++i) {
        mixed[i] = 1000;
        isolated[i] = 0;
    }

    SoundEffects::play(SoundEffects::Effect::Mute);
    assert(SoundEffects::mix(mixed, OPUS_FRAME_SAMPLES) == OPUS_FRAME_SAMPLES);
    SoundEffects::play(SoundEffects::Effect::Mute);
    assert(SoundEffects::mix(isolated, OPUS_FRAME_SAMPLES) == OPUS_FRAME_SAMPLES);
    bool audible = false;
    for (size_t i = 0; i < OPUS_FRAME_SAMPLES; ++i) {
        assert(mixed[i] == 1000 + isolated[i]);
        audible |= isolated[i] != 0;
    }
    assert(audible);

    SoundEffects::play(SoundEffects::Effect::Startup);
    size_t startupFrames = 0;
    while (size_t count = SoundEffects::mix(isolated, OPUS_FRAME_SAMPLES)) {
        startupFrames += count;
    }
    assert(startupFrames == SAMPLE_RATE * 380 / 1000);

    SoundEffects::play(SoundEffects::Effect::Mute);
    assert(SoundEffects::mix(isolated, OPUS_FRAME_SAMPLES) == OPUS_FRAME_SAMPLES);
    SoundEffects::play(SoundEffects::Effect::Unmute);
    size_t unmuteFrames = 0;
    while (size_t count = SoundEffects::mix(isolated, OPUS_FRAME_SAMPLES)) {
        unmuteFrames += count;
    }
    assert(unmuteFrames == SAMPLE_RATE * 160 / 1000);
    assert(SoundEffects::mix(isolated, OPUS_FRAME_SAMPLES) == 0);
}
