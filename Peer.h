#ifndef PEER_H
#define PEER_H

#include <Arduino.h>
#include "Config.h"

class Peer {
    private:
        uint8_t mac[6];
        unsigned long lastHealthCheck;
        bool inReach;
        int16_t audioBuffer[AUDIO_BUFFER_SAMPLES * OUTPUT_AUDIO_BUFFER_SIZE] = {};
    public:
        Peer(uint8_t *macAddress);
        uint8_t *getMac();
        unsigned long getLastHealthCheck();
        int16_t *getAudioBuffer();
        void addtoAudioBuffer(int16_t *data, size_t bytes);
        void getfromAudioBuffer(int16_t *data, size_t bytes);
        bool isInReach();
        void updateLastHealthCheck();
        void setReachable(bool reachable);
        static uint8_t *parseMacString(const String &macStr);
};

#endif