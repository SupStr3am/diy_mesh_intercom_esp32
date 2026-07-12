#include "Peer.h"

Peer::Peer(uint8_t *macAddress) {
    memcpy(mac, macAddress, 6);
    inReach = true;
}

uint8_t *Peer::getMac() {
    return mac;
}

bool Peer::isInReach() {
    return inReach;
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

unsigned long Peer::getLastHealthCheck() {
    return lastHealthCheck;
}

String Peer::getMacString() {
    char mac_str[18]; // 17 characters for MAC + 1 null terminator
    snprintf(mac_str, sizeof(mac_str), "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return String(mac_str);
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