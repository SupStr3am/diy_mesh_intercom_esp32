#include "SoundEffects.h"
#include "Config.h"

namespace {
struct Tone {
    uint16_t frequency;
    uint16_t milliseconds;
};

constexpr Tone startup[] = {{262, 110}, {330, 110}, {392, 160}};
constexpr Tone mute[] = {{370, 70}, {247, 90}};
constexpr Tone unmute[] = {{247, 70}, {370, 90}};
constexpr Tone batteryWarning[] = {{523, 160}};

constexpr int16_t sine[] = {
    0, 624, 1225, 1778, 2263, 2661, 2956, 3138,
    3200, 3138, 2956, 2661, 2263, 1778, 1225, 624,
    0, -624, -1225, -1778, -2263, -2661, -2956, -3138,
    -3200, -3138, -2956, -2661, -2263, -1778, -1225, -624
};

portMUX_TYPE effectMux = portMUX_INITIALIZER_UNLOCKED;
SoundEffects::Effect pending = SoundEffects::Effect::None;
bool batteryWarningPending = false;

// Only the audio RX task touches playback state.
const Tone* tones = nullptr;
size_t toneCount = 0;
size_t toneIndex = 0;
uint32_t tonePosition = 0;
uint32_t toneSamples = 0;
uint32_t phase = 0;
uint32_t phaseStep = 0;
SoundEffects::Effect activeEffect = SoundEffects::Effect::None;

void startTone() {
    tonePosition = 0;
    toneSamples = SAMPLE_RATE * tones[toneIndex].milliseconds / 1000;
    phase = 0;
    phaseStep = (uint32_t)(((uint64_t)tones[toneIndex].frequency << 32) / SAMPLE_RATE);
}

void startEffect(SoundEffects::Effect effect) {
    switch (effect) {
        case SoundEffects::Effect::Startup:
            tones = startup;
            toneCount = sizeof(startup) / sizeof(startup[0]);
            break;
        case SoundEffects::Effect::Mute:
            tones = mute;
            toneCount = sizeof(mute) / sizeof(mute[0]);
            break;
        case SoundEffects::Effect::Unmute:
            tones = unmute;
            toneCount = sizeof(unmute) / sizeof(unmute[0]);
            break;
        case SoundEffects::Effect::BatteryWarning:
            tones = batteryWarning;
            toneCount = sizeof(batteryWarning) / sizeof(batteryWarning[0]);
            break;
        case SoundEffects::Effect::None:
            return;
    }
    activeEffect = effect;
    toneIndex = 0;
    startTone();
}
}

void SoundEffects::play(Effect effect) {
    portENTER_CRITICAL(&effectMux);
    if (effect == Effect::BatteryWarning) batteryWarningPending = true;
    else pending = effect;
    portEXIT_CRITICAL(&effectMux);
}

size_t SoundEffects::mix(int32_t* samples, size_t frames) {
    portENTER_CRITICAL(&effectMux);
    Effect requested = Effect::None;
    if (activeEffect != Effect::BatteryWarning && pending != Effect::None) {
        requested = pending;
        pending = Effect::None;
    } else if (activeEffect == Effect::None && batteryWarningPending) {
        requested = Effect::BatteryWarning;
        batteryWarningPending = false;
    }
    portEXIT_CRITICAL(&effectMux);

    if (requested != Effect::None) {
        startEffect(requested);
    }
    if (tones == nullptr) {
        return 0;
    }

    const uint32_t fadeSamples = SAMPLE_RATE / 200; // 5 ms fades avoid clicks.
    size_t written = 0;
    while (written < frames && tones != nullptr) {
        uint32_t envelope = fadeSamples;
        if (tonePosition < envelope) envelope = tonePosition;
        const uint32_t remaining = toneSamples - tonePosition - 1;
        if (remaining < envelope) envelope = remaining;
        samples[written++] += (sine[phase >> 27] * (int32_t)envelope) / (int32_t)fadeSamples;
        phase += phaseStep;
        if (++tonePosition == toneSamples) {
            if (++toneIndex == toneCount) {
                tones = nullptr;
                activeEffect = Effect::None;
            } else {
                startTone();
            }
        }
    }
    return written;
}
