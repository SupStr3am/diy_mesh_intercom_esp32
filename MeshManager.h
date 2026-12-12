#ifndef MESHMANAGER_H
#define MESHMANAGER_H

#include "Peer.h"
#include <esp_now.h>
#include <Arduino.h>

class HardwareControls;

static constexpr int MAX_TOPOLOGY_NODES = 20;

struct TopologyNode {
    mac_addr mac;
    bool direct;
    uint8_t neighborCount;
    mac_addr neighbors[MAX_LSA_PEERS];
    bool hasStatus;
    unsigned long lastLSATimestamp;
    int8_t battery;
    uint8_t outputVolume;
    uint8_t micVolume;
    uint8_t talkGroup;
    bool muted;
};

struct TopologyIndex {
    int count;
    bool incomplete;
    mac_addr nodes[MAX_TOPOLOGY_NODES];
};

static_assert(sizeof(TopologyIndex) <= 136, "Topology index must fit on the HTTP stack");
static_assert(sizeof(TopologyNode) <= 320, "Topology node must fit on the HTTP stack");

struct MeshDiagnostics {
    uint32_t healthReceived;
    uint32_t audioReceived;
    uint32_t audioSendErrors;
};

class MeshManager {
    private:
        static MeshManager* instance;
        static void onEspNowRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len);
        static health_message healthMessage;
        static lsa_message lsaMessage;
        static portMUX_TYPE topologyMux;
        static Peer* topologyNodes[MAX_TOPOLOGY_NODES];
        static int topologyCount;
        static bool topologyIncomplete;
        static MeshDiagnostics diagnostics;
        static void updateTopologyLocked(Peer& peer);
        static void sendAudio(const uint8_t* destination, const struct_message& message);
        static void applyEspNowRate(const uint8_t* peerAddress);
        void noteDirectNeighbor(const uint8_t* mac);
    public:
        MeshManager();
        bool init();
        Peer* addPeer(mac_addr mac, bool direct);
        void removePeer(Peer* peer);
        Peer* getPeer(mac_addr mac);
        int getDirectPeerMacs(mac_addr* out, int maxCount);
        int getPeerCount();
        bool hasReachablePeers();
        void getTopologyIndex(TopologyIndex& out);
        bool getTopologyNode(const mac_addr& mac, TopologyNode& out);
        void getDiagnostics(MeshDiagnostics& out);
        Peer* getPeerAt(int index);
        void compileShortestNextHopPaths();
        void publishMessage(struct_message &msg);
        void forwardMessage(struct_message &msg);
        void maintainDirectPeers();
        void sendHealthMessage();
        void sendLSAMessage(const HardwareControls& controls);
        void forwardLSAMessage(lsa_message &msg);
};

#endif