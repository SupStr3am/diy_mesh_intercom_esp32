#ifndef MICEXPANDER_H
#define MICEXPANDER_H

#include <stddef.h>
#include <stdint.h>

class MicExpander {
public:
    MicExpander(uint16_t openLevel, uint16_t closeLevel, uint32_t holdSamples,
                uint32_t attackSamples, uint32_t releaseSamples, uint16_t minimumGainQ15);
    void reset();
    void process(int16_t* samples, size_t count, bool enabled);
    // True once the gate has closed and finished ramping down to its minimum gain.
    bool isIdle() const { return !open && rampRemaining == 0; }

private:
    void startRamp(int32_t target, uint32_t samples);

    const uint32_t openLevelQ8;
    const uint32_t closeLevelQ8;
    const uint32_t holdSamples;
    const uint32_t attackSamples;
    const uint32_t releaseSamples;
    const int32_t minimumGainQ24;
    uint32_t envelopeQ8 = 0;
    uint32_t holdRemaining = 0;
    uint32_t rampRemaining = 0;
    int32_t gainQ24 = 1 << 24;
    int32_t rampTargetQ24 = 1 << 24;
    int32_t rampStepQ24 = 0;
    bool open = true;
};

#endif
