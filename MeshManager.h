#ifndef MESHMANAGER_H
#define MESHMANAGER_H

#include "Peer.h"
#include <esp_now.h>
#include <Arduino.h>
#include <List.hpp>

class MeshManager {
    private:
        static List<Peer*> peers;
        static MeshManager* instance;
        static void onEspNowRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len);
        static health_message healthMessage;
        static lsa_message lsaMessage;
    public:
        MeshManager();
        bool init();
        Peer* addPeer(mac_addr mac, bool direct);
        void removePeer(Peer* peer);
        Peer* getPeer(mac_addr mac);
        int getDirectPeerMacs(mac_addr* out, int maxCount);
        int getPeerCount();
        Peer* getPeerAt(int index);
        void compileShortestNextHopPaths();
        void publishMessage(struct_message &msg);
        void forwardMessage(struct_message &msg);
        void maintainDirectPeers();
        void sendHealthMessage();
        void sendLSAMessage();
        void forwardLSAMessage(lsa_message &msg);
};

#endif