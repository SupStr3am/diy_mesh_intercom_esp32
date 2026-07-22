#ifndef PEER_MANAGER_H
#define PEER_MANAGER_H

#include <Arduino.h>
#include <List.hpp>
#include "Peer.h"

class PeerManager {
    private:
        List<Peer*> peers;
    public:
        PeerManager();
        void addPeer(Peer *peer);
        Peer *getPeer(const uint8_t *mac_address);
        List<Peer*> &get_peers();
        String exportPeersToJson();
        static List<Peer*> readPeersFromJson(const String &jsonString);
        size_t getPeerCount() const { return peers.getSize(); }
};

#endif