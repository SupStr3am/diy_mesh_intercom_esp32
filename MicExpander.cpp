#include "MicExpander.h"

namespace {
constexpr int32_t UNITY_GAIN_Q24 = 1 << 24;
}

MicExpander::MicExpander(uint16_t openLevel, uint16_t closeLevel, uint32_t holdSamples,
                         uint32_t attackSamples, uint32_t releaseSamples, uint16_t minimumGainQ15)
    : openLevelQ8(static_cast<uint32_t>(openLevel) << 8),
      closeLevelQ8(static_cast<uint32_t>(closeLevel) << 8),
      holdSamples(holdSamples),
      attackSamples(attackSamples),
      releaseSamples(releaseSamples),
      minimumGainQ24(static_cast<int32_t>(minimumGainQ15) << 9) {
    reset();
}

void MicExpander::reset() {
    envelopeQ8 = 0;
    holdRemaining = holdSamples;
    rampRemaining = 0;
    gainQ24 = UNITY_GAIN_Q24;
    rampTargetQ24 = UNITY_GAIN_Q24;
    rampStepQ24 = 0;
    open = true;
}

void MicExpander::startRamp(int32_t target, uint32_t samples) {
    rampTargetQ24 = target;
    rampRemaining = samples;
    rampStepQ24 = (target - gainQ24) / static_cast<int32_t>(samples);
}

void MicExpander::process(int16_t* samples, size_t count, bool enabled) {
    if (!enabled) {
        reset();
        return;
    }

    for (size_t i = 0; i < count; ++i) {
        const int32_t input = samples[i];
        const uint32_t magnitude = static_cast<uint32_t>(input < 0 ? -input : input);
        // A 128-sample exponential envelope is about 5 ms at 24 kHz.
        envelopeQ8 = (envelopeQ8 * 127 + (magnitude << 8)) >> 7;

        if (envelopeQ8 >= openLevelQ8) {
            holdRemaining = holdSamples;
            if (!open) {
                open = true;
                startRamp(UNITY_GAIN_Q24, attackSamples);
            }
        } else if (open) {
            if (envelopeQ8 >= closeLevelQ8) {
                holdRemaining = holdSamples;
            } else if (holdRemaining > 0) {
                --holdRemaining;
            } else {
                open = false;
                startRamp(minimumGainQ24, releaseSamples);
            }
        }

        if (rampRemaining > 0) {
            gainQ24 += rampStepQ24;
            if (--rampRemaining == 0) gainQ24 = rampTargetQ24;
        }
        const int32_t gainQ15 = gainQ24 >> 9;
        samples[i] = static_cast<int16_t>((input * gainQ15) / 32768);
    }
}
