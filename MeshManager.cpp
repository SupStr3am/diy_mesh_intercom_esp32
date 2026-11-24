#include "MeshManager.h"
#include "Peer.h"
#include "HardwareControls.h"
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Config.h>
#include <Arduino.h>
#include <List.hpp>


List<Peer*> MeshManager::peers;
MeshManager* MeshManager::instance = nullptr;

mac_addr DEVICE_MAC;
health_message MeshManager::healthMessage;
lsa_message MeshManager::lsaMessage;
portMUX_TYPE MeshManager::topologyMux = portMUX_INITIALIZER_UNLOCKED;
Peer* MeshManager::topologyNodes[MAX_TOPOLOGY_NODES] = {};
int MeshManager::topologyCount = 0;
bool MeshManager::topologyIncomplete = false;
MeshDiagnostics MeshManager::diagnostics = {};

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
    if (instance == nullptr || data == nullptr || (len != (int)sizeof(struct_message) && len != (int)sizeof(lsa_message) && len != (int)sizeof(health_message))) {
        return;
    }

    // Handle health messages
    if (len == (int)sizeof(health_message)){
        portENTER_CRITICAL(&topologyMux);
        ++diagnostics.healthReceived;
        portEXIT_CRITICAL(&topologyMux);
        mac_addr srcMac;
        memcpy(srcMac.bytes, info->src_addr, sizeof(srcMac.bytes));
        Peer* peer = instance->addPeer(srcMac, true);
        if (peer == nullptr) {
            return;
        }
        portENTER_CRITICAL(&topologyMux);
        const bool becameDirect = peer->processDirectHealthMessage(*(health_message*)data);
        updateTopologyLocked(*peer);
        portEXIT_CRITICAL(&topologyMux);
        if (becameDirect) {
            instance->compileShortestNextHopPaths();
        }
        return;
    }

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
            lsaMsg->muted > 1 || lsaMsg->peer_count > MAX_LSA_PEERS) {
            Serial.println("Invalid LSA received");
            return;
        }

        Peer* peer = instance->addPeer(sourceMac, false);
        if (peer == nullptr) {
            return;
        }

        const unsigned long now = millis();
        const int receivedCount = lsaMsg->peer_count;
        portENTER_CRITICAL(&topologyMux);
        const int8_t distance = (int8_t)(lsaMsg->sequence - peer->lastLSASequence);
        if (peer->hasLSA && (distance == 0 ||
            (distance < 0 && now - peer->lastLSATimestamp < LSA_STATUS_STALE_MS))) {
            portEXIT_CRITICAL(&topologyMux);
            return;
        }
        peer->lastLSASequence = lsaMsg->sequence;
        peer->lastLSATimestamp = now;
        peer->hasLSA = true;
        peer->battery = lsaMsg->battery;
        peer->outputVolume = lsaMsg->output_volume;
        peer->micVolume = lsaMsg->mic_volume;
        peer->muted = lsaMsg->muted != 0;
        bool changed = (peer->directPeerCount != receivedCount) ||
            (memcmp(peer->directPeers, lsaMsg->direct_peers, receivedCount * sizeof(mac_addr)) != 0);

        if (changed) {
            memcpy(peer->directPeers, lsaMsg->direct_peers, receivedCount * sizeof(mac_addr));
            peer->directPeerCount = receivedCount;
        }
        updateTopologyLocked(*peer);
        portEXIT_CRITICAL(&topologyMux);
        if (changed) instance->compileShortestNextHopPaths();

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
    WiFi.mode(WIFI_STA);

    esp_wifi_get_mac(WIFI_IF_STA, DEVICE_MAC.bytes);

    if (esp_now_init() != ESP_OK)
    {
        Serial.println("ESP-NOW init failed.");
        return false;
    }

    esp_now_register_recv_cb(onEspNowRecv);

    //add broadcast peer
    esp_now_peer_info_t broadcastPeer = {};
    memcpy(broadcastPeer.peer_addr, BROADCAST_MAC, sizeof(BROADCAST_MAC));
    broadcastPeer.channel = 0;
    broadcastPeer.encrypt = false;
    esp_now_add_peer(&broadcastPeer);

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
        return nullptr;
    }

    Peer* peer = new Peer(mac, direct);
    peers.add(peer);
    portENTER_CRITICAL(&topologyMux);
    updateTopologyLocked(*peer);
    portEXIT_CRITICAL(&topologyMux);
    return peer;
}

void MeshManager::removePeer(Peer* peer) {
    if (peer == nullptr) {
        return;
    }

    for (int i = 0; i < peers.getSize(); ++i) {
        Peer* existingPeer = peers.get(i);
        if (memcmp(existingPeer->macAddress, peer->macAddress, sizeof(mac_addr)) == 0) {
            esp_now_del_peer(peer->macAddress);
            peers.remove(i);
            portENTER_CRITICAL(&topologyMux);
            for (int j = 0; j < topologyCount; ++j) {
                if (topologyNodes[j] == peer) {
                    topologyNodes[j] = topologyNodes[--topologyCount];
                    break;
                }
            }
            portEXIT_CRITICAL(&topologyMux);
            return;
        }
    }
}

Peer* MeshManager::getPeer(mac_addr mac) {
    for (int i = 0; i < peers.getSize(); ++i) {
        Peer* peer = peers.get(i);
        if (memcmp(peer->macAddress, mac.bytes, sizeof(mac_addr)) == 0) {
            return peer;
        }
    }
    return nullptr;
}

// Copies the MACs of all directly connected peers into out and returns how many were written.
int MeshManager::getDirectPeerMacs(mac_addr* out, int maxCount) {
    int count = 0;
    for (int i = 0; i < peers.getSize() && count < maxCount; ++i) {
        Peer* peer = peers.get(i);
        if (peer->isDirect) {
            memcpy(out[count].bytes, peer->macAddress, sizeof(mac_addr));
            count++;
        }
    }
    return count;
}

int MeshManager::getPeerCount() {
    return peers.getSize();
}

Peer* MeshManager::getPeerAt(int index) {
    if (index < 0 || index >= peers.getSize()) {
        return nullptr;
    }
    return peers.get(index);
}

void MeshManager::compileShortestNextHopPaths() {
    const int peerCount = peers.getSize();
    if (peerCount == 0) {
        return;
    }

    Peer** previousHop = new Peer*[peerCount];
    bool* visited = new bool[peerCount];

    for (int i = 0; i < peerCount; ++i) {
        previousHop[i] = nullptr;
        visited[i] = false;
    }

    List<Peer*> queue;

    for (int i = 0; i < peerCount; ++i) {
        Peer* peer = peers.get(i);
        if (peer == nullptr) {
            continue;
        }

        if (peer->isDirect) {
            visited[i] = true;
            queue.add(peer);
            memcpy(peer->nextHopTo, peer->macAddress, sizeof(peer->nextHopTo));
        } else {
            memset(peer->nextHopTo, 0, sizeof(peer->nextHopTo));
        }
    }

    while (queue.getSize() > 0) {
        Peer* current = queue.get(0);
        queue.remove(0);

        int currentIndex = -1;
        for (int i = 0; i < peerCount; ++i) {
            if (peers.get(i) == current) {
                currentIndex = i;
                break;
            }
        }

        if (currentIndex < 0) {
            continue;
        }

        for (int i = 0; i < current->directPeerCount; ++i) {
            mac_addr neighborMac = current->directPeers[i];
            Peer* neighbor = getPeer(neighborMac);
            if (neighbor == nullptr) {
                continue;
            }

            int neighborIndex = -1;
            for (int j = 0; j < peerCount; ++j) {
                if (peers.get(j) == neighbor) {
                    neighborIndex = j;
                    break;
                }
            }

            if (neighborIndex < 0 || visited[neighborIndex]) {
                continue;
            }

            visited[neighborIndex] = true;
            // Remember the first hop on the path, not just the previous node.
            previousHop[neighborIndex] = current->isDirect ? current : previousHop[currentIndex];
            queue.add(neighbor);
        }
    }

    for (int i = 0; i < peerCount; ++i) {
        Peer* peer = peers.get(i);
        if (peer == nullptr) {
            continue;
        }

        if (peer->isDirect) {
            memcpy(peer->nextHopTo, peer->macAddress, sizeof(peer->nextHopTo));
            continue;
        }

        if (visited[i] && previousHop[i] != nullptr) {
            memcpy(peer->nextHopTo, previousHop[i]->macAddress, sizeof(peer->nextHopTo));
        } else {
            memset(peer->nextHopTo, 0, sizeof(peer->nextHopTo));
        }
    }

    delete[] previousHop;
    delete[] visited;
}

void MeshManager::publishMessage(struct_message &msg) {
    static const uint8_t noRoute[6] = {};
    for (int i = 0; i < peers.getSize(); ++i) {
        Peer* peer = peers.get(i);
        if (peer == nullptr) {
            continue;
        }

        memcpy(msg.destination_mac, peer->macAddress, sizeof(mac_addr));
        const uint8_t* nextHop = peer->isDirect ? peer->macAddress : peer->nextHopTo;
        if (memcmp(nextHop, noRoute, sizeof(noRoute)) == 0) {
            continue;
        }
        esp_err_t result = esp_now_send(nextHop, (uint8_t*)&msg, sizeof(struct_message));
        if (result != ESP_OK) {
            portENTER_CRITICAL(&topologyMux);
            ++diagnostics.audioSendErrors;
            portEXIT_CRITICAL(&topologyMux);
            Serial.printf("ESP-NOW audio send error: %d\n", (int)result);
        }
    }
}

void MeshManager::forwardMessage(struct_message &msg) {
    if (msg.ttl == 0) {
        return;
    }

    msg.ttl--;

    Peer* peer = getPeer(*(mac_addr*)msg.destination_mac);
    if (peer == nullptr) {
        return;
    }

    if (peer->isDirect) {
        esp_now_send(peer->macAddress, (uint8_t*)&msg, sizeof(struct_message));
    } else {
        esp_now_send(peer->nextHopTo, (uint8_t*)&msg, sizeof(struct_message));
    }
}

void MeshManager::maintainDirectPeers() {
    unsigned long currentTime = millis();
    for (int i = 0; i < peers.getSize(); ++i) {
        Peer* peer = peers.get(i);
        if (peer == nullptr) {
            continue;
        }

        portENTER_CRITICAL(&topologyMux);
        const bool timedOut = peer->isDirect && (currentTime - peer->lastDirectMessageTimestamp > DIRECT_PEER_TIMEOUT_MS);
        if (timedOut) {
            peer->isDirect = false;
            updateTopologyLocked(*peer);
            memset(peer->nextHopTo, 0, sizeof(peer->nextHopTo));
        }
        portEXIT_CRITICAL(&topologyMux);
        if (timedOut) {
            compileShortestNextHopPaths();
        }
    }
}

void MeshManager::sendHealthMessage() {
    healthMessage.sequence++;
    esp_now_send(BROADCAST_MAC, (uint8_t*)&healthMessage, sizeof(health_message));
}

void MeshManager::sendLSAMessage(const HardwareControls& controls) {
    lsaMessage.sequence++;
    lsaMessage.battery = static_cast<int8_t>(controls.getCachedBatteryPercentage());
    lsaMessage.output_volume = static_cast<uint8_t>(controls.getOutputVolume());
    lsaMessage.mic_volume = static_cast<uint8_t>(controls.getMicVolume());
    lsaMessage.muted = controls.isMicMuted() ? 1 : 0;
    memset(lsaMessage.direct_peers, 0, sizeof(lsaMessage.direct_peers));
    lsaMessage.peer_count = (uint8_t)getDirectPeerMacs(lsaMessage.direct_peers, MAX_LSA_PEERS);
    esp_now_send(BROADCAST_MAC, (uint8_t*)&lsaMessage, sizeof(lsa_message));
}

void MeshManager::forwardLSAMessage(lsa_message &msg) {
    esp_now_send(BROADCAST_MAC, (uint8_t*)&msg, sizeof(lsa_message));
}
