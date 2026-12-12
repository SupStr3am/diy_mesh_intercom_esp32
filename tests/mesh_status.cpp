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
    uint8_t getTalkGroup() const { return 3; }
    bool isMicMuted() const { return true; }
};

static unsigned long clockMs = 0;
static esp_now_recv_cb_t receiveCallback = nullptr;
static std::vector<uint8_t> sent;
static std::vector<mac_addr> destinations;
static bool failAdd = false;
static bool failSend = false;
static bool failCallback = false;
static int deinitializations = 0;
static int criticalCountdown = 0;
static mac_addr refreshDuringMaintenance;
SerialType Serial;
WiFiType WiFi;
unsigned long millis() { return clockMs; }
esp_err_t esp_now_init() { return ESP_OK; }
esp_err_t esp_now_deinit() { ++deinitializations; return ESP_OK; }
esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t callback) {
    receiveCallback = callback;
    return failCallback ? 1 : ESP_OK;
}
esp_err_t esp_now_add_peer(const esp_now_peer_info_t*) { return failAdd ? 1 : ESP_OK; }
esp_err_t esp_now_del_peer(const uint8_t*) { return ESP_OK; }
static int rateConfigs = 0;
esp_err_t esp_now_set_peer_rate_config(const uint8_t*, esp_now_rate_config_t* config) {
    assert(config->rate == WIFI_PHY_RATE_12M);
    ++rateConfigs;
    return ESP_OK;
}
esp_err_t esp_now_send(const uint8_t* destination, const uint8_t* data, size_t length) {
    sent.assign(data, data + length);
    mac_addr mac;
    memcpy(mac.bytes, destination, sizeof(mac.bytes));
    destinations.push_back(mac);
    return failSend ? 1 : ESP_OK;
}
esp_err_t esp_wifi_get_mac(int, uint8_t* out) { memset(out, 0x11, 6); return ESP_OK; }

#include "../Peer.cpp"
#include "../MeshManager.cpp"

static void receive(const lsa_message& message) {
    esp_now_recv_info_t info = {};
    receiveCallback(&info, reinterpret_cast<const uint8_t*>(&message), sizeof(message));
}

static void receiveHealth(const mac_addr& source) {
    health_message message = {};
    memcpy(message.source_mac, source.bytes, sizeof(source.bytes));
    esp_now_recv_info_t info = {};
    info.src_addr = source.bytes;
    receiveCallback(&info, reinterpret_cast<const uint8_t*>(&message), sizeof(message));
}

void beforeCritical() {
    if (criticalCountdown > 0 && --criticalCountdown == 0) {
        ++clockMs;
        receiveHealth(refreshDuringMaintenance);
    }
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
    static_assert(sizeof(lsa_message) == 247, "unexpected wire size");
    static_assert(sizeof(TopologyIndex) <= 136, "topology index must stay small");
    static_assert(sizeof(TopologyNode) <= 320, "single-node snapshot must fit on the HTTP stack");
    MeshManager mesh;
    if (argc > 1 && strcmp(argv[1], "callback-failure") == 0) {
        failCallback = true;
        assert(!mesh.init() && deinitializations == 1);
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "broadcast-failure") == 0) {
        failAdd = true;
        assert(!mesh.init() && deinitializations == 1);
        return 0;
    }
    assert(mesh.init());
    assert(rateConfigs == 1);
    if (argc > 1 && strcmp(argv[1], "talk-group") == 0) {
        static_assert(sizeof(struct_message) != 236, "legacy audio must have a different size");
        mac_addr source, destination, relay;
        memset(source.bytes, 0x31, 6);
        memset(destination.bytes, 0x32, 6);
        memcpy(relay.bytes, DEVICE_MAC.bytes, 6);
        Peer* origin = mesh.addPeer(source, true);
        assert(origin && mesh.addPeer(destination, true));
        struct_message audio = {};
        memcpy(audio.source_mac, source.bytes, 6);
        memcpy(audio.destination_mac, destination.bytes, 6);
        audio.ttl = 3;
        audio.talkGroup = 1;
        audio.protocol = AUDIO_PROTOCOL_VERSION;
        esp_now_recv_info_t info = {};
        info.src_addr = source.bytes;
        sent.clear();
        receiveCallback(&info, reinterpret_cast<const uint8_t*>(&audio), sizeof(audio));
        assert(sent.size() == sizeof(audio));
        struct_message forwarded;
        memcpy(&forwarded, sent.data(), sizeof(forwarded));
        assert(forwarded.talkGroup == 1 && forwarded.ttl == 2);
        assert(memcmp(destinations.back().bytes, destination.bytes, 6) == 0);

        memcpy(DEVICE_MAC.bytes, destination.bytes, 6);
        info.src_addr = relay.bytes;
        receiveCallback(&info, reinterpret_cast<const uint8_t*>(&forwarded), sizeof(forwarded));
        assert(origin->rxQueueCount() == 1);
        forwarded.talkGroup = 0;
        receiveCallback(&info, reinterpret_cast<const uint8_t*>(&forwarded), sizeof(forwarded));
        forwarded.talkGroup = 2;
        forwarded.protocol = 0;
        receiveCallback(&info, reinterpret_cast<const uint8_t*>(&forwarded), sizeof(forwarded));
        receiveCallback(&info, reinterpret_cast<const uint8_t*>(&audio), 236);
        assert(origin->rxQueueCount() == 1);
        struct_message received = {};
        assert(origin->popRxMessage(received) && received.talkGroup == 1);
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "neighbor") == 0) {
        // Frames relayed by R reveal R as a direct neighbour, but not the original source X.
        mac_addr relay, origin;
        memset(relay.bytes, 0x51, 6);
        memset(origin.bytes, 0x52, 6);
        lsa_message advert = {};
        advert.talk_group = 1;
        advert.output_volume = 10;
        advert.mic_volume = 20;
        memcpy(advert.source_mac, origin.bytes, 6);
        esp_now_recv_info_t info = {};
        info.src_addr = relay.bytes;
        receiveCallback(&info, reinterpret_cast<const uint8_t*>(&advert), sizeof(advert));
        TestSnapshot snapshot;
        getSnapshot(mesh, snapshot);
        assert(snapshot.count == 2 && rateConfigs == 3);
        for (int i = 0; i < snapshot.count; ++i) {
            const bool isRelay = memcmp(snapshot.nodes[i].mac.bytes, relay.bytes, 6) == 0;
            assert(snapshot.nodes[i].direct == isRelay);
        }
        // Audio addressed to another node still refreshes the relay's direct link.
        struct_message audio = {};
        memcpy(audio.source_mac, origin.bytes, 6);
        memset(audio.destination_mac, 0x77, 6);
        audio.ttl = 3;
        clockMs += DIRECT_PEER_TIMEOUT_MS - 1;
        receiveCallback(&info, reinterpret_cast<const uint8_t*>(&audio), sizeof(audio));
        clockMs += DIRECT_PEER_TIMEOUT_MS - 1;
        mesh.maintainDirectPeers();
        getSnapshot(mesh, snapshot);
        for (int i = 0; i < snapshot.count; ++i) {
            if (memcmp(snapshot.nodes[i].mac.bytes, relay.bytes, 6) == 0) assert(snapshot.nodes[i].direct);
        }
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "jitter") == 0) {
        mac_addr mac;
        memset(mac.bytes, 0x61, 6);
        Peer peer(mac, true);
        struct_message in = {};
        for (uint16_t i = 0; i < 20; ++i) {
            in.sequence = i;
            peer.pushRxMessage(in);
        }
        assert(peer.rxQueueCount() == RX_RING_SLOTS - 1);
        struct_message out = {};
        assert(peer.popRxMessage(out));
        // The newest packets survive and the queue is cut back to the target depth.
        assert(out.sequence == 20 - RX_JITTER_TARGET_PACKETS);
        assert(peer.rxQueueCount() == RX_JITTER_TARGET_PACKETS - 1);
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "overflow") == 0) {
        lsa_message node = {};
        node.talk_group = 1;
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
        links.talk_group = 1;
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
    if (argc > 1 && strcmp(argv[1], "discovery") == 0) {
        mac_addr first, second;
        memset(first.bytes, 0x31, 6);
        memset(second.bytes, 0x32, 6);
        assert(mesh.addPeer(first, true));
        lsa_message links = {};
        links.talk_group = 1;
        links.output_volume = 10;
        links.mic_volume = 20;
        memcpy(links.source_mac, first.bytes, 6);
        links.peer_count = 1;
        links.direct_peers[0] = second;
        receive(links);

        memcpy(links.source_mac, second.bytes, 6);
        links.peer_count = 0;
        receive(links);
        Peer* remote = mesh.getPeer(second);
        assert(remote && memcmp(remote->nextHopTo, first.bytes, 6) == 0);

        clockMs = LSA_STATUS_STALE_MS;
        mesh.getPeer(first)->lastDirectMessageTimestamp = clockMs;
        mesh.maintainDirectPeers();
        const uint8_t noRoute[6] = {};
        assert(memcmp(remote->nextHopTo, noRoute, 6) == 0);
        memcpy(links.source_mac, first.bytes, 6);
        links.peer_count = 1;
        links.direct_peers[0] = second;
        receive(links);
        assert(memcmp(remote->nextHopTo, first.bytes, 6) == 0);

        mesh.getPeer(first)->isDirect = false;
        mesh.compileShortestNextHopPaths();
        sent.clear();
        struct_message audio = {};
        audio.ttl = 2;
        memcpy(audio.destination_mac, second.bytes, 6);
        mesh.forwardMessage(audio);
        assert(sent.empty());
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "join") == 0) {
        mac_addr first, second;
        memset(first.bytes, 0x31, 6);
        memset(second.bytes, 0x32, 6);
        clockMs = 100;
        assert(!mesh.hasReachablePeers());
        receiveHealth(first);
        assert(mesh.hasReachablePeers());
        refreshDuringMaintenance = first;
        criticalCountdown = 3;
        mesh.maintainDirectPeers();
        assert(mesh.getPeer(first)->isDirect);
        struct_message audio = {};
        destinations.clear();
        mesh.publishMessage(audio);
        assert(destinations.size() == 1 && memcmp(destinations[0].bytes, first.bytes, 6) == 0);
        receiveHealth(second);
        assert(mesh.getPeerCount() == 2);
        destinations.clear();
        mesh.publishMessage(audio);
        assert(destinations.size() == 2);
        clockMs = mesh.getPeer(first)->lastDirectMessageTimestamp + DIRECT_PEER_TIMEOUT_MS + 1;
        receiveHealth(second);
        mesh.maintainDirectPeers();
        assert(!mesh.getPeer(first)->isDirect);
        assert(mesh.hasReachablePeers());
        destinations.clear();
        mesh.publishMessage(audio);
        assert(destinations.size() == 1 && memcmp(destinations[0].bytes, second.bytes, 6) == 0);
        receiveHealth(first);
        assert(mesh.getPeer(first)->isDirect);
        destinations.clear();
        mesh.publishMessage(audio);
        assert(destinations.size() == 2);
        failSend = true;
        const int printsBefore = Serial.prints;
        mesh.publishMessage(audio);
        audio.ttl = 2;
        memcpy(audio.destination_mac, second.bytes, 6);
        mesh.forwardMessage(audio);
        MeshDiagnostics counters;
        mesh.getDiagnostics(counters);
        assert(counters.audioSendErrors == 3 && Serial.prints == printsBefore + 1);
        clockMs += 1000;
        mesh.forwardMessage(audio);
        mesh.getDiagnostics(counters);
        assert(counters.audioSendErrors == 4 && Serial.prints == printsBefore + 2);
        return 0;
    }
    HardwareControls controls;
    mesh.sendLSAMessage(controls);
    lsa_message sentStatus;
    memcpy(&sentStatus, sent.data(), sizeof(sentStatus));
    assert(sentStatus.battery == -1 && sentStatus.output_volume == 11);
    assert(sentStatus.mic_volume == 23 && sentStatus.muted == 1);
    assert(sentStatus.talk_group == 3);

    lsa_message message = {};
    message.talk_group = 2;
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
    assert(snapshot.nodes[0].talkGroup == 2);
    assert(sent.size() == sizeof(message) && memcmp(sent.data(), &message, sizeof(message)) == 0);

    sent.clear();
    clockMs = 1000;
    receive(message);
    getSnapshot(mesh, snapshot);
    assert(sent.empty() && snapshot.nodes[0].lastLSATimestamp == 100);

    message.sequence = 201;
    message.battery = 70;
    message.output_volume = 33;
    message.talk_group = 3;
    clockMs = 2000;
    receive(message);
    getSnapshot(mesh, snapshot);
    assert(snapshot.nodes[0].battery == 70 && snapshot.nodes[0].outputVolume == 33);
    assert(snapshot.nodes[0].talkGroup == 3);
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
    assert(!sent.empty() && snapshot.nodes[0].lastLSATimestamp == 32000);
    sent.clear();
    clockMs = 62000;
    message.sequence = 100;
    receive(message);
    getSnapshot(mesh, snapshot);
    assert(!sent.empty() && snapshot.nodes[0].lastLSATimestamp == 62000);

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
    message.output_volume = MAX_VOLUME + 1;
    receive(message);
    assert(sent.empty());
    message.output_volume = 12;
    message.talk_group = 0;
    receive(message);
    assert(sent.empty());
    message.talk_group = 4;
    receive(message);
    assert(sent.empty());
    message.talk_group = 1;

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
