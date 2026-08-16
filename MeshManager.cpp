#include "MeshManager.h"
#include "Peer.h"
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Config.h>
#include <Arduino.h>
#include <List.hpp>


List<Peer*> MeshManager::peers;
MeshManager* MeshManager::instance = nullptr;

health_message MeshManager::healthMessage;
lsa_message MeshManager::lsaMessage;

void MeshManager::onEspNowRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
    if (instance == nullptr || data == nullptr || (len != (int)sizeof(struct_message) && len != (int)sizeof(lsa_message) && len != (int)sizeof(health_message))) {
        return;
    }

    // Handle health messages
    if (len == (int)sizeof(health_message)){
        mac_addr srcMac;
        memcpy(srcMac.bytes, info->src_addr, sizeof(srcMac.bytes));
        Peer* peer = instance->addPeer(new Peer(srcMac, true));
        peer->processDirectHealthMessage(*(health_message*)data);
        return;
    }

    // Handle LSA messages
    if (len == (int)sizeof(lsa_message)){
        lsa_message* lsaMsg = (lsa_message*)data;
        mac_addr sourceMac;
        memcpy(sourceMac.bytes, lsaMsg->source_mac, sizeof(sourceMac.bytes));
        Peer* peer = instance->addPeer(new Peer(sourceMac, false));

        if (peer->lastLSASequence >= lsaMsg->sequence) {
            return;
        }
        peer->lastLSASequence = lsaMsg->sequence;

        List<mac_addr> receivedDirectPeers;
        for (int i = 0; i < lsaMsg->direct_peers.getSize(); ++i) {
            receivedDirectPeers.add(lsaMsg->direct_peers.get(i));
        }

        bool changed = (peer->directPeers.getSize() != receivedDirectPeers.getSize());
        if (!changed) {
            for (int i = 0; i < receivedDirectPeers.getSize(); ++i) {
                mac_addr existing = peer->directPeers.get(i);
                mac_addr incoming = receivedDirectPeers.get(i);
                if (memcmp(existing.bytes, incoming.bytes, sizeof(existing.bytes)) != 0) {
                    changed = true;
                    break;
                }
            }
        }

        if (changed) {
            peer->directPeers = receivedDirectPeers;
            instance->compileShortestNextHopPaths();
        }

        instance->forwardLSAMessage(*lsaMsg);
        
        return;
    }

    // Handle audio messages    
    struct_message* msg = (struct_message*)data;
    mac_addr destMac;
    memcpy(destMac.bytes, msg->destination_mac, sizeof(destMac.bytes));
    if (memcmp(destMac.bytes, DEVICE_MAC.bytes, sizeof(destMac.bytes)) != 0) {
        instance->forwardMessage(*msg);
        return;
    }

    Peer* peer = instance->getPeer(destMac);
    if (peer == nullptr) {
        return;
    }

    portENTER_CRITICAL(&peer->rxRingMux);

    uint8_t nextHead = (peer->rxHead + 1) % RX_RING_SLOTS;
    if (nextHead == peer->rxTail) {
        portEXIT_CRITICAL(&peer->rxRingMux);
        return;
    }

    peer->rxRing[peer->rxHead].full = false;
    memcpy(&peer->rxRing[peer->rxHead].msg, data, sizeof(struct_message));
    peer->rxRing[peer->rxHead].full = true;
    peer->rxHead = nextHead;

    portEXIT_CRITICAL(&peer->rxRingMux);
}


MeshManager::MeshManager() {
    peers = List<Peer*>();
    instance = this;
}

bool MeshManager::init() {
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

Peer* MeshManager::addPeer(Peer* peer) {
    if (peer == nullptr) {
        return nullptr;
    }

    for (int i = 0; i < peers.getSize(); ++i) {
        Peer* existingPeer = peers.get(i);
        if (memcmp(existingPeer->macAddress, peer->macAddress, sizeof(mac_addr)) == 0) {
            return existingPeer;
        }
    }

    esp_now_peer_info_t peerInfo = {};
    memcpy(peerInfo.peer_addr, peer->macAddress, sizeof(mac_addr));
    peerInfo.channel = 0;
    peerInfo.encrypt = false;

    if (esp_now_add_peer(&peerInfo) != ESP_OK) {
        Serial.println("Failed to add peer.");
        return nullptr;
    }

    peers.add(peer);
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

List<mac_addr> MeshManager::getDirectPeers() {
    List<mac_addr> directPeers;
    for (int i = 0; i < peers.getSize(); ++i) {
        Peer* peer = peers.get(i);
        if (peer->isDirect) {
            directPeers.add(*(mac_addr*)(peer->macAddress));
        }
    }
    return directPeers;
}

List<Peer*> MeshManager::getPeers() {
    return peers;
}

void MeshManager::compileShortestNextHopPaths() {
    const int peerCount = peers.getSize();
    if (peerCount == 0) {
        return;
    }

    int* distances = new int[peerCount];
    Peer** previousHop = new Peer*[peerCount];
    bool* visited = new bool[peerCount];

    for (int i = 0; i < peerCount; ++i) {
        distances[i] = 9999;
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
            distances[i] = 1;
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

        for (int i = 0; i < current->directPeers.getSize(); ++i) {
            mac_addr neighborMac = current->directPeers.get(i);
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
            distances[neighborIndex] = distances[currentIndex] + 1;
            previousHop[neighborIndex] = current;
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

    delete[] distances;
    delete[] previousHop;
    delete[] visited;
}

void MeshManager::publishMessage(struct_message &msg) {
    for (int i = 0; i < peers.getSize(); ++i) {
        Peer* peer = peers.get(i);
        if (peer == nullptr) {
            continue;
        }

        memcpy(msg.destination_mac, peer->macAddress, sizeof(mac_addr));
        if (peer->isDirect) {
            esp_now_send(peer->macAddress, (uint8_t*)&msg, sizeof(struct_message));
        } else {
            esp_now_send(peer->nextHopTo, (uint8_t*)&msg, sizeof(struct_message));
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

        if (peer->isDirect && (currentTime - peer->lastDirectMessageTimestamp > DIRECT_PEER_TIMEOUT_MS)) {
            peer->isDirect = false;
            memset(peer->nextHopTo, 0, sizeof(peer->nextHopTo));
            compileShortestNextHopPaths();
        }
    }
}

void MeshManager::sendHealthMessage() {
    healthMessage.sequence++;
    esp_now_send(BROADCAST_MAC, (uint8_t*)&healthMessage, sizeof(health_message));
}

void MeshManager::sendLSAMessage() {
    lsaMessage.sequence++;
    lsaMessage.direct_peers = getDirectPeers();
    esp_now_send(BROADCAST_MAC, (uint8_t*)&lsaMessage, sizeof(lsa_message));
}

void MeshManager::forwardLSAMessage(lsa_message &msg) {
    esp_now_send(BROADCAST_MAC, (uint8_t*)&msg, sizeof(lsa_message));
}
