#include <cassert>
#include <vector>
#include "MeshManager.h"
#include <WiFi.h>
#include <esp_wifi.h>

#define HARDWARECONTROLS_H
class HardwareControls {
public:
    int getCachedBatteryPercentage() const { return -1; }
    int getOutputVolume() const { return 11; }
    int getMicVolume() const { return 23; }
    bool isMicMuted() const { return true; }
};

static unsigned long clockMs = 0;
static esp_now_recv_cb_t receiveCallback = nullptr;
static std::vector<uint8_t> sent;
static bool failAdd = false;
SerialType Serial;
WiFiType WiFi;
unsigned long millis() { return clockMs; }
esp_err_t esp_now_init() { return ESP_OK; }
esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t callback) { receiveCallback = callback; return ESP_OK; }
esp_err_t esp_now_add_peer(const esp_now_peer_info_t*) { return failAdd ? 1 : ESP_OK; }
esp_err_t esp_now_del_peer(const uint8_t*) { return ESP_OK; }
esp_err_t esp_now_send(const uint8_t*, const uint8_t* data, size_t length) {
    sent.assign(data, data + length);
    return ESP_OK;
}
esp_err_t esp_wifi_get_mac(int, uint8_t* out) { memset(out, 0x11, 6); return ESP_OK; }

#include "../Peer.cpp"
#include "../MeshManager.cpp"

static void receive(const lsa_message& message) {
    esp_now_recv_info_t info = {};
    receiveCallback(&info, reinterpret_cast<const uint8_t*>(&message), sizeof(message));
}

struct TestSnapshot {
    int count;
    bool incomplete;
    TopologyNode nodes[MAX_TOPOLOGY_NODES];
};

static void getSnapshot(MeshManager& mesh, TestSnapshot& out) {
    TopologyIndex index;
    mesh.getTopologyIndex(index);
    out.count = index.count;
    out.incomplete = index.incomplete;
    for (int i = 0; i < index.count; ++i) {
        assert(mesh.getTopologyNode(index.nodes[i], out.nodes[i]));
    }
}

int main(int argc, char** argv) {
    static_assert(sizeof(lsa_message) == 246, "unexpected wire size");
    static_assert(sizeof(TopologyIndex) <= 136, "topology index must stay small");
    static_assert(sizeof(TopologyNode) <= 320, "single-node snapshot must fit on the HTTP stack");
    MeshManager mesh;
    assert(mesh.init());
    if (argc > 1 && strcmp(argv[1], "overflow") == 0) {
        lsa_message node = {};
        node.output_volume = 10;
        node.mic_volume = 20;
        for (int i = 0; i <= MAX_TOPOLOGY_NODES; ++i) {
            memset(node.source_mac, 0x40 + i, 6);
            receive(node);
        }
        TestSnapshot full;
        getSnapshot(mesh, full);
        assert(full.count == MAX_TOPOLOGY_NODES && full.incomplete);
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "routes") == 0) {
        mac_addr first, second, third;
        memset(first.bytes, 0x31, 6);
        memset(second.bytes, 0x32, 6);
        memset(third.bytes, 0x33, 6);
        Peer* direct = mesh.addPeer(first, true);
        Peer* relay = mesh.addPeer(second, false);
        Peer* remote = mesh.addPeer(third, false);
        assert(direct && relay && remote);
        lsa_message links = {};
        links.output_volume = 10;
        links.mic_volume = 20;
        links.peer_count = 1;
        memcpy(links.source_mac, first.bytes, 6);
        links.direct_peers[0] = second;
        receive(links);
        memcpy(links.source_mac, second.bytes, 6);
        links.direct_peers[0] = third;
        receive(links);
        mesh.compileShortestNextHopPaths();
        assert(memcmp(relay->nextHopTo, first.bytes, 6) == 0);
        assert(memcmp(remote->nextHopTo, first.bytes, 6) == 0);
        TopologyNode node;
        assert(mesh.getTopologyNode(second, node) && node.neighborCount == 1);
        assert(memcmp(node.neighbors[0].bytes, third.bytes, 6) == 0);
        direct->isDirect = false;
        mesh.compileShortestNextHopPaths();
        const uint8_t noRoute[6] = {};
        assert(memcmp(remote->nextHopTo, noRoute, 6) == 0);
        return 0;
    }
    HardwareControls controls;
    mesh.sendLSAMessage(controls);
    lsa_message sentStatus;
    memcpy(&sentStatus, sent.data(), sizeof(sentStatus));
    assert(sentStatus.battery == -1 && sentStatus.output_volume == 11);
    assert(sentStatus.mic_volume == 23 && sentStatus.muted == 1);

    lsa_message message = {};
    memset(message.source_mac, 0x22, 6);
    message.sequence = 200;
    message.battery = -1;
    message.output_volume = 12;
    message.mic_volume = 24;
    message.muted = 1;
    clockMs = 100;
    receive(message);
    TestSnapshot snapshot;
    getSnapshot(mesh, snapshot);
    assert(snapshot.count == 1 && snapshot.nodes[0].hasStatus);
    assert(snapshot.nodes[0].battery == -1 && snapshot.nodes[0].outputVolume == 12);
    assert(snapshot.nodes[0].micVolume == 24 && snapshot.nodes[0].muted);
    assert(sent.size() == sizeof(message) && memcmp(sent.data(), &message, sizeof(message)) == 0);

    sent.clear();
    clockMs = 1000;
    receive(message);
    getSnapshot(mesh, snapshot);
    assert(sent.empty() && snapshot.nodes[0].lastLSATimestamp == 100);

    message.sequence = 201;
    message.battery = 70;
    message.output_volume = 33;
    clockMs = 2000;
    receive(message);
    getSnapshot(mesh, snapshot);
    assert(snapshot.nodes[0].battery == 70 && snapshot.nodes[0].outputVolume == 33);
    assert(snapshot.nodes[0].neighborCount == 0 && snapshot.nodes[0].lastLSATimestamp == 2000);

    sent.clear();
    message.sequence = 100;
    clockMs = 2100;
    receive(message);
    assert(sent.empty());
    clockMs = 32000;
    message.sequence = 201;
    receive(message);
    getSnapshot(mesh, snapshot);
    assert(sent.empty() && snapshot.nodes[0].lastLSATimestamp == 2000);
    message.sequence = 100;
    receive(message);
    getSnapshot(mesh, snapshot);
    assert(!sent.empty() && snapshot.nodes[0].lastLSATimestamp == 32000);

    message.sequence = 128;
    clockMs = 0xfffffff0UL;
    receive(message);
    message.sequence = 255;
    receive(message);
    message.sequence = 0;
    clockMs = 10;
    receive(message);
    getSnapshot(mesh, snapshot);
    assert(snapshot.nodes[0].lastLSATimestamp == 10);

    sent.clear();
    message.sequence = 1;
    message.output_volume = 0;
    receive(message);
    assert(sent.empty());
    message.output_volume = 12;

    memset(message.source_mac, 0x44, 6);
    message.battery = 42;
    message.output_volume = 17;
    receive(message);
    getSnapshot(mesh, snapshot);
    assert(snapshot.count == 2 && snapshot.nodes[1].battery == 42);
    assert(snapshot.nodes[0].battery == 70 && snapshot.nodes[0].outputVolume == 33);
    message.sequence++;
    message.peer_count = MAX_LSA_PEERS;
    for (int i = 0; i < MAX_LSA_PEERS; ++i) {
        memset(message.direct_peers[i].bytes, i + 1, sizeof(mac_addr));
    }
    receive(message);
    getSnapshot(mesh, snapshot);
    assert(snapshot.nodes[1].neighborCount == MAX_LSA_PEERS);
    assert(memcmp(snapshot.nodes[1].neighbors, message.direct_peers, sizeof(message.direct_peers)) == 0);

    failAdd = true;
    memset(message.source_mac, 0x33, 6);
    receive(message);
    getSnapshot(mesh, snapshot);
    assert(snapshot.incomplete);

    mac_addr removed;
    memset(removed.bytes, 0x22, sizeof(removed.bytes));
    Peer* peer = mesh.getPeer(removed);
    assert(peer != nullptr);
    mesh.removePeer(peer);
    TopologyNode removedNode;
    assert(!mesh.getTopologyNode(removed, removedNode));
    getSnapshot(mesh, snapshot);
    assert(snapshot.count == 1 && snapshot.nodes[0].battery == 42);
}
