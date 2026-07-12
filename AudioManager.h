#ifndef AUDIOMANAGER_H
#define AUDIOMANAGER_H

#include <Arduino.h>

class AudioManager {
    public:
        AudioManager();
        void init();
        void playAudio(const uint8_t* audioData, size_t dataSize);
        byte* recordAudio(size_t& dataSize);
};

#endif