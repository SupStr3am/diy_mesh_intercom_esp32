#include "Peer.h"

Peer::Peer(uint8_t *macAddress) {
    memcpy(mac, macAddress, 6);
    inReach = true;
}

uint8_t *Peer::getMac() {
    return mac;
}

unsigned long Peer::getLastHealthCheck() {
    return lastHealthCheck;
}

bool Peer::isInReach() {
    return inReach;
}

int16_t *Peer::getAudioBuffer() {
    return audioBuffer;
}

void Peer::getfromAudioBuffer(int16_t *data, size_t bytes) {
    if (data == nullptr || bytes == 0) {
        return;
    }
    memcpy(data, audioBuffer, bytes);
}

void Peer::addtoAudioBuffer(int16_t *data, size_t bytes) {
    if (data == nullptr || bytes == 0) {
        return;
    }
    memmove(audioBuffer, audioBuffer + bytes / sizeof(int16_t), sizeof(audioBuffer) - bytes);
    memcpy(audioBuffer + (sizeof(audioBuffer) - bytes) / sizeof(int16_t), data, bytes);
}


void Peer::updateLastHealthCheck() {
    lastHealthCheck = millis();
    inReach = true;
    Serial.printf("[Peer] Updated last health check for peer: %02X:%02X:%02X:%02X:%02X:%02X at %lu ms\n",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], lastHealthCheck);
}

void Peer::setReachable(bool reachable) {
    inReach = reachable;
    Serial.printf("[Peer] Set peer %02X:%02X:%02X:%02X:%02X:%02X reachable: %s\n",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5],
                  reachable ? "true" : "false");
}



uint8_t *Peer::parseMacString(const String &macStr) {
    uint8_t *mac = new uint8_t[6];
    unsigned int parsed_mac[6];
    int parsed_count = sscanf(
        macStr.c_str(),
        "%02X:%02X:%02X:%02X:%02X:%02X",
        &parsed_mac[0], &parsed_mac[1], &parsed_mac[2],
        &parsed_mac[3], &parsed_mac[4], &parsed_mac[5]
    );
    if (parsed_count != 6) {
        Serial.println("[Peer] Invalid MAC format");
        delete[] mac;
        return nullptr;
    }
    for (size_t i = 0; i < 6; ++i) {
        mac[i] = static_cast<uint8_t>(parsed_mac[i]);
    }
    return mac;
}