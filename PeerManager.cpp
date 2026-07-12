#include "Peer.h"
#include "PeerManager.h"
#include <List.hpp>

PeerManager::PeerManager(){
    peers = List<Peer*>();
}

void PeerManager::addPeer(Peer *peer) {
    peers.add(peer);
    Serial.printf("[PeerManager] Added peer with MAC: %02X:%02X:%02X:%02X:%02X:%02X\n",
                  peer->getMac()[0], peer->getMac()[1], peer->getMac()[2],
                  peer->getMac()[3], peer->getMac()[4], peer->getMac()[5]);
}

Peer *PeerManager::getPeer(const uint8_t *mac_address) {
    for (size_t i = 0; i < peers.getSize(); ++i) {
        uint8_t *peerMac = peers[i]->getMac();
        if (memcmp(peerMac, mac_address, 6) == 0) {
            return peers[i];
        }
    }
    Serial.println("[PeerManager] Peer not found.");
    return nullptr;
}

List<Peer*> &PeerManager::get_peers() {
    return peers;
}

String PeerManager::exportPeersToJson() {
    String json = "[";
    for (size_t i = 0; i < peers.getSize(); ++i) {
        uint8_t *mac = peers[i]->getMac();
        json += String("{\"mac\":\"") + String(mac[0], HEX) + ":" + String(mac[1], HEX) + ":" +
                String(mac[2], HEX) + ":" + String(mac[3], HEX) + ":" +
                String(mac[4], HEX) + ":" + String(mac[5], HEX) + "\"}";
        if (i < peers.getSize() - 1) {
            json += ",";
        }
    }
    json += "]";
    return json;
}

List<Peer*> PeerManager::readPeersFromJson(const String &jsonString) {
    List<Peer*> peerList;
    int startIndex = 0;
    while (true) {
        int macStart = jsonString.indexOf("\"mac\":\"", startIndex);
        if (macStart == -1) break;
        macStart += 7; // Move past the "mac":" part
        int macEnd = jsonString.indexOf("\"", macStart);
        if (macEnd == -1) break;

        String macStr = jsonString.substring(macStart, macEnd);
        uint8_t *mac = Peer::parseMacString(macStr);
        if (mac == nullptr) {
            continue; // Skip invalid MAC addresses
        }
        Peer *peer = new Peer(mac);
        peerList.add(peer);
        delete[] mac; // Free the allocated memory

        startIndex = macEnd + 1; // Move past the closing quote
    }
    return peerList;
}