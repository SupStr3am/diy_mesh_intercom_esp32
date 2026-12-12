#include "MeshManager.h"
#include "Peer.h"
#include "HardwareControls.h"
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Config.h>
#include <Arduino.h>
#include <new>


MeshManager* MeshManager::instance = nullptr;

mac_addr DEVICE_MAC;
health_message MeshManager::healthMessage;
lsa_message MeshManager::lsaMessage;
portMUX_TYPE MeshManager::topologyMux = portMUX_INITIALIZER_UNLOCKED;
Peer* MeshManager::topologyNodes[MAX_TOPOLOGY_NODES] = {};
int MeshManager::topologyCount = 0;
bool MeshManager::topologyIncomplete = false;
MeshDiagnostics MeshManager::diagnostics = {};
namespace {
unsigned long lastAudioErrorLog = 0;
bool audioErrorLogged = false;
constexpr wifi_phy_rate_t ESPNOW_PHY_RATE = WIFI_PHY_RATE_12M;
}

// ESP-NOW defaults to 1 Mbit/s, where a 235-byte audio frame occupies the channel for about 3 ms.
// Four devices already saturate that, so health messages are lost and nodes appear to disconnect.
void MeshManager::applyEspNowRate(const uint8_t* peerAddress) {
    esp_now_rate_config_t rate = {};
    rate.phymode = WIFI_PHY_MODE_11G;
    rate.rate = ESPNOW_PHY_RATE;
    rate.ersu = false;
    rate.dcm = false;
    const esp_err_t result = esp_now_set_peer_rate_config(peerAddress, &rate);
    if (result != ESP_OK) Serial.printf("ESP-NOW rate config failed: %d\n", static_cast<int>(result));
}

// Any frame received from a neighbour proves a direct link, not only health messages.
void MeshManager::noteDirectNeighbor(const uint8_t* mac) {
    if (mac == nullptr) return;
    mac_addr neighbor;
    memcpy(neighbor.bytes, mac, sizeof(neighbor.bytes));
    if (memcmp(neighbor.bytes, DEVICE_MAC.bytes, sizeof(neighbor.bytes)) == 0) return;
    const bool newPeer = getPeer(neighbor) == nullptr;
    Peer* peer = addPeer(neighbor, true);
    if (peer == nullptr) return;
    portENTER_CRITICAL(&topologyMux);
    const bool becameDirect = peer->markDirect();
    updateTopologyLocked(*peer);
    portEXIT_CRITICAL(&topologyMux);
    if (becameDirect || newPeer) compileShortestNextHopPaths();
}

void MeshManager::sendAudio(const uint8_t* destination, const struct_message& message) {
    const esp_err_t result = esp_now_send(destination, reinterpret_cast<const uint8_t*>(&message), sizeof(message));
    if (result == ESP_OK) return;
    portENTER_CRITICAL(&topologyMux);
    const unsigned long now = millis();
    const uint32_t errors = ++diagnostics.audioSendErrors;
    const bool logError = !audioErrorLogged || now - lastAudioErrorLog >= 1000;
    if (logError) {
        audioErrorLogged = true;
        lastAudioErrorLog = now;
    }
    portEXIT_CRITICAL(&topologyMux);
    if (logError) Serial.printf("ESP-NOW audio send error: %d (total %lu)\n",
                                static_cast<int>(result), static_cast<unsigned long>(errors));
}

void MeshManager::updateTopologyLocked(Peer& peer) {
    int index = 0;
    while (index < topologyCount && topologyNodes[index] != &peer) ++index;
    if (index == topologyCount) {
        if (topologyCount < MAX_TOPOLOGY_NODES) topologyNodes[topologyCount++] = &peer;
        else topologyIncomplete = true;
    }
}

void MeshManager::getTopologyIndex(TopologyIndex& out) {
    portENTER_CRITICAL(&topologyMux);
    out.count = topologyCount;
    out.incomplete = topologyIncomplete;
    for (int i = 0; i < topologyCount; ++i) {
        memcpy(out.nodes[i].bytes, topologyNodes[i]->macAddress, sizeof(mac_addr));
    }
    portEXIT_CRITICAL(&topologyMux);
}

bool MeshManager::getTopologyNode(const mac_addr& mac, TopologyNode& out) {
    bool found = false;
    portENTER_CRITICAL(&topologyMux);
    for (int i = 0; i < topologyCount; ++i) {
        const Peer& peer = *topologyNodes[i];
        if (memcmp(peer.macAddress, mac.bytes, sizeof(mac_addr)) != 0) continue;
        memcpy(out.mac.bytes, peer.macAddress, sizeof(mac_addr));
        out.direct = peer.isDirect;
        out.neighborCount = peer.directPeerCount;
        memcpy(out.neighbors, peer.directPeers, out.neighborCount * sizeof(mac_addr));
        out.hasStatus = peer.hasLSA;
        out.lastLSATimestamp = peer.lastLSATimestamp;
        out.battery = peer.battery;
        out.outputVolume = peer.outputVolume;
        out.micVolume = peer.micVolume;
        out.talkGroup = peer.talkGroup;
        out.muted = peer.muted;
        found = true;
        break;
    }
    portEXIT_CRITICAL(&topologyMux);
    return found;
}

void MeshManager::getDiagnostics(MeshDiagnostics& out) {
    portENTER_CRITICAL(&topologyMux);
    out = diagnostics;
    portEXIT_CRITICAL(&topologyMux);
}

void MeshManager::onEspNowRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
    if (instance == nullptr || info == nullptr || data == nullptr || (len != (int)sizeof(struct_message) && len != (int)sizeof(lsa_message) && len != (int)sizeof(health_message))) {
        return;
    }

    // Handle health messages
    if (len == (int)sizeof(health_message)){
        if (info->src_addr == nullptr) return;
        portENTER_CRITICAL(&topologyMux);
        ++diagnostics.healthReceived;
        portEXIT_CRITICAL(&topologyMux);
        instance->noteDirectNeighbor(info->src_addr);
        return;
    }

    // The transmitter of any other frame (audio, LSA, forwarded or not) is a direct neighbour too.
    instance->noteDirectNeighbor(info->src_addr);

    // Handle LSA messages
    if (len == (int)sizeof(lsa_message)){
        lsa_message* lsaMsg = (lsa_message*)data;
        mac_addr sourceMac;
        memcpy(sourceMac.bytes, lsaMsg->source_mac, sizeof(sourceMac.bytes));
        if (memcmp(sourceMac.bytes, DEVICE_MAC.bytes, sizeof(sourceMac.bytes)) == 0) {
            return; // Our own LSA came back around.
        }
        if (lsaMsg->battery < -1 || lsaMsg->battery > 100 ||
            lsaMsg->output_volume < MIN_VOLUME || lsaMsg->output_volume > MAX_VOLUME ||
            lsaMsg->mic_volume < MIN_VOLUME || lsaMsg->mic_volume > MAX_VOLUME ||
            lsaMsg->talk_group < MIN_TALK_GROUP || lsaMsg->talk_group > MAX_TALK_GROUP ||
            lsaMsg->muted > 1 || lsaMsg->peer_count > MAX_LSA_PEERS) {
            Serial.println("Invalid LSA received");
            return;
        }

        const bool newPeer = instance->getPeer(sourceMac) == nullptr;
        Peer* peer = instance->addPeer(sourceMac, false);
        if (peer == nullptr) {
            return;
        }

        const unsigned long now = millis();
        const int receivedCount = lsaMsg->peer_count;
        portENTER_CRITICAL(&topologyMux);
        const int8_t distance = (int8_t)(lsaMsg->sequence - peer->lastLSASequence);
        const bool wasStale = peer->hasLSA &&
            (peer->lsaRoutingExpired || now - peer->lastLSATimestamp >= LSA_STATUS_STALE_MS);
        if (peer->hasLSA && distance <= 0 &&
            now - peer->lastLSATimestamp < LSA_STATUS_STALE_MS) {
            portEXIT_CRITICAL(&topologyMux);
            return;
        }
        peer->lastLSASequence = lsaMsg->sequence;
        peer->lastLSATimestamp = now;
        peer->hasLSA = true;
        peer->lsaRoutingExpired = false;
        peer->battery = lsaMsg->battery;
        peer->outputVolume = lsaMsg->output_volume;
        peer->micVolume = lsaMsg->mic_volume;
        peer->talkGroup = lsaMsg->talk_group;
        peer->muted = lsaMsg->muted != 0;
        bool changed = (peer->directPeerCount != receivedCount) ||
            (memcmp(peer->directPeers, lsaMsg->direct_peers, receivedCount * sizeof(mac_addr)) != 0);

        if (changed) {
            memcpy(peer->directPeers, lsaMsg->direct_peers, receivedCount * sizeof(mac_addr));
            peer->directPeerCount = receivedCount;
        }
        updateTopologyLocked(*peer);
        portEXIT_CRITICAL(&topologyMux);
        if (changed || newPeer || wasStale) instance->compileShortestNextHopPaths();

        instance->forwardLSAMessage(*lsaMsg);
        
        return;
    }

    // Handle audio messages    
    struct_message* msg = (struct_message*)data;
    mac_addr destMac;
    memcpy(destMac.bytes, msg->destination_mac, sizeof(destMac.bytes));
    if (memcmp(destMac.bytes, DEVICE_MAC.bytes, sizeof(destMac.bytes)) != 0) {
        struct_message forwarded;
        memcpy(&forwarded, data, sizeof(struct_message));
        instance->forwardMessage(forwarded);
        return;
    }

    if (msg->protocol != AUDIO_PROTOCOL_VERSION ||
        msg->talkGroup < MIN_TALK_GROUP || msg->talkGroup > MAX_TALK_GROUP) {
        Serial.println("Invalid audio protocol or talk group");
        return;
    }

    portENTER_CRITICAL(&topologyMux);
    ++diagnostics.audioReceived;
    portEXIT_CRITICAL(&topologyMux);
    mac_addr sourceMac;
    memcpy(sourceMac.bytes, msg->source_mac, sizeof(sourceMac.bytes));
    Peer* peer = instance->getPeer(sourceMac);
    if (peer == nullptr) {
        return;
    }

    peer->pushRxMessage(*msg);
}


MeshManager::MeshManager() {}

bool MeshManager::init() {
    instance = this;
    if (!WiFi.mode(WIFI_STA)) {
        Serial.println("Mesh: Wi-Fi station mode failed.");
        return false;
    }

    if (esp_wifi_get_mac(WIFI_IF_STA, DEVICE_MAC.bytes) != ESP_OK) {
        Serial.println("Mesh: unable to read station MAC address.");
        return false;
    }

    if (esp_now_init() != ESP_OK)
    {
        Serial.println("ESP-NOW init failed.");
        return false;
    }

    if (esp_now_register_recv_cb(onEspNowRecv) != ESP_OK) {
        Serial.println("ESP-NOW receive callback registration failed.");
        esp_now_deinit();
        return false;
    }

    //add broadcast peer
    esp_now_peer_info_t broadcastPeer = {};
    memcpy(broadcastPeer.peer_addr, BROADCAST_MAC, sizeof(BROADCAST_MAC));
    broadcastPeer.channel = 0;
    broadcastPeer.encrypt = false;
    if (esp_now_add_peer(&broadcastPeer) != ESP_OK) {
        Serial.println("ESP-NOW broadcast peer registration failed.");
        esp_now_deinit();
        return false;
    }
    applyEspNowRate(BROADCAST_MAC);

    healthMessage.sequence = 0;
    memcpy(healthMessage.source_mac, DEVICE_MAC.bytes, sizeof(mac_addr));
    
    lsaMessage.sequence = 0;
    memcpy(lsaMessage.source_mac, DEVICE_MAC.bytes, sizeof(mac_addr));

    return true;
}

Peer* MeshManager::addPeer(mac_addr mac, bool direct) {
    Peer* existingPeer = getPeer(mac);
    if (existingPeer != nullptr) {
        return existingPeer;
    }

    portENTER_CRITICAL(&topologyMux);
    const bool full = topologyCount >= MAX_TOPOLOGY_NODES;
    if (full) topologyIncomplete = true;
    portEXIT_CRITICAL(&topologyMux);
    if (full) {
        Serial.println("Mesh: peer capacity reached");
        return nullptr;
    }

    Peer* peer = new (std::nothrow) Peer(mac, direct);
    if (peer == nullptr) {
        Serial.println("Mesh: peer allocation failed");
        portENTER_CRITICAL(&topologyMux);
        topologyIncomplete = true;
        portEXIT_CRITICAL(&topologyMux);
        return nullptr;
    }

    esp_now_peer_info_t peerInfo = {};
    memcpy(peerInfo.peer_addr, mac.bytes, sizeof(mac_addr));
    peerInfo.channel = 0;
    peerInfo.encrypt = false;

    const esp_err_t addResult = esp_now_add_peer(&peerInfo);
    if (addResult != ESP_OK) {
        Serial.printf("Failed to add peer: %d\n", (int)addResult);
        portENTER_CRITICAL(&topologyMux);
        topologyIncomplete = true;
        portEXIT_CRITICAL(&topologyMux);
        delete peer;
        return nullptr;
    }
    applyEspNowRate(peer->macAddress);

    portENTER_CRITICAL(&topologyMux);
    const bool inserted = topologyCount < MAX_TOPOLOGY_NODES;
    if (inserted) updateTopologyLocked(*peer);
    else topologyIncomplete = true;
    portEXIT_CRITICAL(&topologyMux);
    if (!inserted) {
        Serial.println("Mesh: peer capacity reached");
        esp_now_del_peer(peer->macAddress);
        delete peer;
        return nullptr;
    }
    return peer;
}

void MeshManager::removePeer(Peer* peer) {
    if (peer == nullptr) {
        return;
    }

    bool removed = false;
    portENTER_CRITICAL(&topologyMux);
    for (int i = 0; i < topologyCount; ++i) {
        if (topologyNodes[i] == peer) {
            topologyNodes[i] = topologyNodes[--topologyCount];
            removed = true;
            break;
        }
    }
    portEXIT_CRITICAL(&topologyMux);
    if (removed) esp_now_del_peer(peer->macAddress);
}

Peer* MeshManager::getPeer(mac_addr mac) {
    Peer* result = nullptr;
    portENTER_CRITICAL(&topologyMux);
    for (int i = 0; i < topologyCount; ++i) {
        if (memcmp(topologyNodes[i]->macAddress, mac.bytes, sizeof(mac_addr)) == 0) {
            result = topologyNodes[i];
            break;
        }
    }
    portEXIT_CRITICAL(&topologyMux);
    return result;
}

// Copies the MACs of all directly connected peers into out and returns how many were written.
int MeshManager::getDirectPeerMacs(mac_addr* out, int maxCount) {
    int count = 0;
    portENTER_CRITICAL(&topologyMux);
    for (int i = 0; i < topologyCount && count < maxCount; ++i) {
        Peer* peer = topologyNodes[i];
        if (peer->isDirect) {
            memcpy(out[count].bytes, peer->macAddress, sizeof(mac_addr));
            count++;
        }
    }
    portEXIT_CRITICAL(&topologyMux);
    return count;
}

int MeshManager::getPeerCount() {
    portENTER_CRITICAL(&topologyMux);
    const int count = topologyCount;
    portEXIT_CRITICAL(&topologyMux);
    return count;
}

bool MeshManager::hasReachablePeers() {
    static const uint8_t noRoute[6] = {};
    bool reachable = false;
    portENTER_CRITICAL(&topologyMux);
    for (int i = 0; i < topologyCount; ++i) {
        const Peer& peer = *topologyNodes[i];
        if (peer.isDirect || memcmp(peer.nextHopTo, noRoute, sizeof(noRoute)) != 0) {
            reachable = true;
            break;
        }
    }
    portEXIT_CRITICAL(&topologyMux);
    return reachable;
}

Peer* MeshManager::getPeerAt(int index) {
    portENTER_CRITICAL(&topologyMux);
    Peer* peer = index >= 0 && index < topologyCount ? topologyNodes[index] : nullptr;
    portEXIT_CRITICAL(&topologyMux);
    return peer;
}

void MeshManager::compileShortestNextHopPaths() {
    int queue[MAX_TOPOLOGY_NODES];
    int firstHop[MAX_TOPOLOGY_NODES];
    int head = 0;
    int tail = 0;

    portENTER_CRITICAL(&topologyMux);
    for (int i = 0; i < topologyCount; ++i) {
        firstHop[i] = -1;
        if (topologyNodes[i]->isDirect) {
            firstHop[i] = i;
            queue[tail++] = i;
        }
    }

    while (head < tail) {
        const int current = queue[head++];
        const Peer& peer = *topologyNodes[current];
        if (peer.lsaRoutingExpired) continue;
        for (int i = 0; i < peer.directPeerCount; ++i) {
            for (int j = 0; j < topologyCount; ++j) {
                if (firstHop[j] < 0 &&
                    memcmp(topologyNodes[j]->macAddress, peer.directPeers[i].bytes, sizeof(mac_addr)) == 0) {
                    firstHop[j] = firstHop[current];
                    queue[tail++] = j;
                    break;
                }
            }
        }
    }
    for (int i = 0; i < topologyCount; ++i) {
        Peer& peer = *topologyNodes[i];
        if (firstHop[i] >= 0) {
            memcpy(peer.nextHopTo, topologyNodes[firstHop[i]]->macAddress, sizeof(peer.nextHopTo));
        } else {
            memset(peer.nextHopTo, 0, sizeof(peer.nextHopTo));
        }
    }
    portEXIT_CRITICAL(&topologyMux);
}

void MeshManager::publishMessage(struct_message &msg) {
    static const uint8_t noRoute[6] = {};
    for (int i = 0; i < getPeerCount(); ++i) {
        Peer* peer = getPeerAt(i);
        if (peer == nullptr) {
            continue;
        }

        uint8_t nextHop[6];
        portENTER_CRITICAL(&topologyMux);
        memcpy(msg.destination_mac, peer->macAddress, sizeof(mac_addr));
        memcpy(nextHop, peer->isDirect ? peer->macAddress : peer->nextHopTo, sizeof(nextHop));
        portEXIT_CRITICAL(&topologyMux);
        if (memcmp(nextHop, noRoute, sizeof(noRoute)) == 0) {
            continue;
        }
        sendAudio(nextHop, msg);
    }
}

void MeshManager::forwardMessage(struct_message &msg) {
    if (msg.ttl == 0) {
        return;
    }

    msg.ttl--;

    mac_addr destination;
    memcpy(destination.bytes, msg.destination_mac, sizeof(destination.bytes));
    Peer* peer = getPeer(destination);
    if (peer == nullptr) {
        return;
    }

    static const uint8_t noRoute[6] = {};
    uint8_t nextHop[6];
    portENTER_CRITICAL(&topologyMux);
    memcpy(nextHop, peer->isDirect ? peer->macAddress : peer->nextHopTo, sizeof(nextHop));
    portEXIT_CRITICAL(&topologyMux);
    if (memcmp(nextHop, noRoute, sizeof(noRoute)) == 0) return;
    sendAudio(nextHop, msg);
}

void MeshManager::maintainDirectPeers() {
    bool routesChanged = false;
    for (int i = 0; i < getPeerCount(); ++i) {
        Peer* peer = getPeerAt(i);
        if (peer == nullptr) {
            continue;
        }

        portENTER_CRITICAL(&topologyMux);
        const unsigned long currentTime = millis();
        const bool timedOut = peer->isDirect && (currentTime - peer->lastDirectMessageTimestamp > DIRECT_PEER_TIMEOUT_MS);
        const bool lsaExpired = peer->hasLSA && !peer->lsaRoutingExpired &&
            currentTime - peer->lastLSATimestamp >= LSA_STATUS_STALE_MS;
        if (lsaExpired) peer->lsaRoutingExpired = true;
        if (timedOut) {
            peer->isDirect = false;
            updateTopologyLocked(*peer);
            memset(peer->nextHopTo, 0, sizeof(peer->nextHopTo));
        }
        portEXIT_CRITICAL(&topologyMux);
        routesChanged |= timedOut || lsaExpired;
    }
    if (routesChanged) compileShortestNextHopPaths();
}

void MeshManager::sendHealthMessage() {
    healthMessage.sequence++;
    const esp_err_t result = esp_now_send(BROADCAST_MAC, (uint8_t*)&healthMessage, sizeof(health_message));
    if (result != ESP_OK) Serial.printf("ESP-NOW health send error: %d\n", static_cast<int>(result));
}

void MeshManager::sendLSAMessage(const HardwareControls& controls) {
    lsaMessage.sequence++;
    lsaMessage.battery = static_cast<int8_t>(controls.getCachedBatteryPercentage());
    lsaMessage.output_volume = static_cast<uint8_t>(controls.getOutputVolume());
    lsaMessage.mic_volume = static_cast<uint8_t>(controls.getMicVolume());
    lsaMessage.talk_group = controls.getTalkGroup();
    lsaMessage.muted = controls.isMicMuted() ? 1 : 0;
    memset(lsaMessage.direct_peers, 0, sizeof(lsaMessage.direct_peers));
    lsaMessage.peer_count = (uint8_t)getDirectPeerMacs(lsaMessage.direct_peers, MAX_LSA_PEERS);
    const esp_err_t result = esp_now_send(BROADCAST_MAC, (uint8_t*)&lsaMessage, sizeof(lsa_message));
    if (result != ESP_OK) Serial.printf("ESP-NOW LSA send error: %d\n", static_cast<int>(result));
}

void MeshManager::forwardLSAMessage(lsa_message &msg) {
    const esp_err_t result = esp_now_send(BROADCAST_MAC, (uint8_t*)&msg, sizeof(lsa_message));
    if (result != ESP_OK) Serial.printf("ESP-NOW LSA forwarding error: %d\n", static_cast<int>(result));
}
