#pragma once

#include <Arduino.h>

namespace SoundEffects {
enum class Effect : uint8_t { None, Startup, Mute, Unmute };

// The newest request replaces any effect already playing.
void play(Effect effect);
size_t mix(int32_t* samples, size_t frames);
}
