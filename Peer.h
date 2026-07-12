#ifndef PEER_H
#define PEER_H

#include <Arduino.h>

class Peer {
    private:
        uint8_t mac[6];
        unsigned long lastHealthCheck;
        bool inReach;
    public:
        Peer(uint8_t *macAddress);
        uint8_t *getMac();
        bool isInReach();
        void updateLastHealthCheck();
        void setReachable(bool reachable);
        unsigned long getLastHealthCheck();
        String getMacString();
        static uint8_t *parseMacString(const String &macStr);
};

#endif