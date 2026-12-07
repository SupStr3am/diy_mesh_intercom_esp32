#pragma once

#include <Arduino.h>

namespace SoundEffects {
enum class Effect : uint8_t { None, Startup, Mute, Unmute, BatteryWarning };

// Normal effects replace one another; battery warnings wait for the current effect.
void play(Effect effect);
size_t mix(int32_t* samples, size_t frames);
}
