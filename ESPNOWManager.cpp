#include "ESPNOWManager.h"
#include <esp_now.h>
#include "PeerManager.h"
#include "Peer.h"
#include <List.hpp>
#include <WiFi.h>
#include <esp_wifi.h>
#include <cstring>
#include "AudioManager.h"

namespace {
const char *MSG_INIT = "INIT";
const char *MSG_HEALTH_CHECK = "HEALTH_CHECK";
const char *MSG_NEW_PEER = "NEW_PEER";
const char *MSG_KNOWN_PEERS = "KNOWN_PEERS";
const char *MSG_AUDIO = "AUDIO";

struct SeenAudioPacketEntry {
    uint8_t sender_mac[6];
    uint32_t timestamp;
    bool used;
};

constexpr size_t MAX_SEEN_AUDIO_PACKETS = 512;
SeenAudioPacketEntry seenAudioPackets[MAX_SEEN_AUDIO_PACKETS] = {};
size_t seenAudioInsertIndex = 0;

bool is_seen_audio_packet(const uint8_t *sender_mac, uint32_t timestamp) {
    for (size_t i = 0; i < MAX_SEEN_AUDIO_PACKETS; ++i) {
        if (!seenAudioPackets[i].used) {
            continue;
        }
        if (seenAudioPackets[i].timestamp == timestamp && memcmp(seenAudioPackets[i].sender_mac, sender_mac, 6) == 0) {
            return true;
        }
    }
    return false;
}

void remember_audio_packet(const uint8_t *sender_mac, uint32_t timestamp) {
    memcpy(seenAudioPackets[seenAudioInsertIndex].sender_mac, sender_mac, 6);
    seenAudioPackets[seenAudioInsertIndex].timestamp = timestamp;
    seenAudioPackets[seenAudioInsertIndex].used = true;
    seenAudioInsertIndex = (seenAudioInsertIndex + 1) % MAX_SEEN_AUDIO_PACKETS;
}

void build_message(struct_message &message, const char *type, const uint8_t *payload, size_t payload_len) {
    memset(&message, 0, sizeof(message));
    esp_wifi_get_mac(WIFI_IF_STA, message.sender_mac);
    message.timestamp = millis();
    strncpy(message.message_type, type, sizeof(message.message_type) - 1);

    if (payload != nullptr && payload_len > 0) {
        size_t copy_len = payload_len;
        if (copy_len > sizeof(message.payload)) {
            copy_len = sizeof(message.payload);
        }
        memcpy(message.payload, payload, copy_len);
    }
}
} // namespace

PeerManager *ESPNOWManager::peerManager = nullptr;
AudioManager *ESPNOWManager::audioManager = nullptr;

void ESPNOWManager::OnDataSent(const wifi_tx_info_t *tx_info, esp_now_send_status_t status) {
    const uint8_t *mac_addr = tx_info->des_addr;

    Peer *peer = peerManager->getPeer(mac_addr);
    if (peer == nullptr) {
        return;
    }
    
    /*
    if (status != ESP_NOW_SEND_SUCCESS && peer->isInReach()) {
        //Serial.println("[ESPNOW] [SentCallback] Send failed, marking peer as unreachable.");
        peer->setReachable(false);
    } else if (status == ESP_NOW_SEND_SUCCESS && !peer->isInReach()) {
        //Serial.println("[ESPNOW] [SentCallback] Send succeeded, marking peer as reachable.");
        peer->setReachable(true);
    }
    */
}

void ESPNOWManager::OnDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
    const uint8_t* mac = info->src_addr;

    if (len != static_cast<int>(sizeof(struct_message))) {
        return;
    }

    const struct_message *message = reinterpret_cast<const struct_message *>(incomingData);
    if (peerManager->getPeer(mac) == nullptr) {
        add_peer(mac);
        send_init(mac);
        send_new_peer_notification(mac, mac);
        send_known_peers_information(mac);  
    }

    Peer *peer = peerManager->getPeer(mac);

    if (strncmp(message->message_type, MSG_AUDIO, sizeof(message->message_type)) == 0) {
        if (is_seen_audio_packet(message->sender_mac, message->timestamp)) {
            return;
        }
        remember_audio_packet(message->sender_mac, message->timestamp);
        size_t bytes = sizeof(message->payload);
        int16_t* audioPacket = audioManager->outputAudioManipulation(const_cast<uint8_t*>(message->payload), bytes);
        peer->addtoAudioBuffer(audioPacket, bytes);
        
        List<Peer*> excludePeers = List<Peer*>({peerManager->getPeer(mac)});
        //forward_message(message, excludePeers);

    } else if (strncmp(message->message_type, MSG_INIT, sizeof(message->message_type)) == 0) {
        //Serial.println("[ESPNOW] [RecvCallback] Received INIT message.");
    } else if (strncmp(message->message_type, MSG_HEALTH_CHECK, sizeof(message->message_type)) == 0) {
        Peer *peer = peerManager->getPeer(mac);
        if (peer != nullptr) {
            peer->updateLastHealthCheck();
            if (!peer->isInReach()) {
                peer->setReachable(true);
            }
        }
    } else if (strncmp(message->message_type, MSG_NEW_PEER, sizeof(message->message_type)) == 0) {
        const uint8_t *new_peer_mac = message->payload;

        if (peerManager->getPeer(new_peer_mac) != nullptr) {
            return;
        }

        add_peer(new_peer_mac);
        List<Peer*> excludePeers = List<Peer*>({peerManager->getPeer(mac)});
        excludePeers.add(peerManager->getPeer(new_peer_mac));
        forward_message(message, excludePeers);
    } else if (strncmp(message->message_type, MSG_KNOWN_PEERS, sizeof(message->message_type)) == 0) {
        char json_payload[sizeof(message->payload) + 1];
        memcpy(json_payload, message->payload, sizeof(message->payload));
        json_payload[sizeof(message->payload)] = '\0';
        String peers_json = String(json_payload);

        List<Peer*> newPeers = PeerManager::readPeersFromJson(peers_json);
        for (size_t i = 0; i < newPeers.getSize(); ++i) {
            Peer *peer = newPeers[i];
            if (peerManager->getPeer(peer->getMac()) == nullptr) {
                add_peer(peer->getMac());
            }
        }
    }
}
 
void ESPNOWManager::init_espnow(PeerManager &manager, AudioManager &audioManager) {
    ESPNOWManager::peerManager = &manager;
    ESPNOWManager::audioManager = &audioManager;
    Serial.println("[ESPNOW] Initializing ESP-NOW");

    
    if (esp_now_init() != ESP_OK) {
        Serial.println("[ESPNOW] Error initializing ESP-NOW");
        return;
    }
    Serial.println("[ESPNOW] ESP-NOW initialized successfully");

    esp_now_register_send_cb(ESPNOWManager::OnDataSent);
    esp_now_register_recv_cb(ESPNOWManager::OnDataRecv);

    Serial.println("[ESPNOW] ESP-NOW send and receive callbacks registered");
}

void ESPNOWManager::add_peer(const uint8_t *peer_addr) {
    uint8_t own_mac[6];
    esp_wifi_get_mac(WIFI_IF_STA, own_mac);

    if (peer_addr == nullptr || memcmp(peer_addr, own_mac, 6) == 0 || peerManager->getPeer(peer_addr) != nullptr) {
        return;
    }

    Peer *newPeer = new Peer(const_cast<uint8_t*>(peer_addr));
    newPeer->updateLastHealthCheck();
    peerManager->addPeer(newPeer);

    esp_now_peer_info_t peerInfo = {};
    memcpy(peerInfo.peer_addr, peer_addr, 6);
    uint8_t primary_channel = 0;
    wifi_second_chan_t second_channel = WIFI_SECOND_CHAN_NONE;

    if (esp_wifi_get_channel(&primary_channel, &second_channel) == ESP_OK) {
        peerInfo.channel = primary_channel;
    } else {
        peerInfo.channel = 0;
    }
    peerInfo.ifidx = WIFI_IF_STA;
    peerInfo.encrypt = false;
    esp_now_add_peer(&peerInfo);
}

void ESPNOWManager::send_data(const uint8_t *peer_addr, const uint8_t *data, size_t length) {
    esp_err_t result = esp_now_send(peer_addr, data, length);
}

void ESPNOWManager::send_to_all_peers(const uint8_t *data, size_t length, bool onlyReachable, List<Peer*> excludePeers) {
    List<Peer*> &peers = peerManager->get_peers();
    int peerCount = peers.getSize();
    for (size_t i = 0; i < peerCount; ++i) {
        if (onlyReachable && !peers[i]->isInReach()) {
            continue;
        }
        if (excludePeers.getSize() > 0) {
            bool isExcluded = false;
            for (size_t j = 0; j < excludePeers.getSize(); ++j) {
                if (memcmp(peers[i]->getMac(), excludePeers[j]->getMac(), 6) == 0) {
                    isExcluded = true;
                    break;
                }
            }
            if (isExcluded) {
                continue;
            }
        }
        send_data(peers[i]->getMac(), data, length);
    }
}

void ESPNOWManager::send_init(const uint8_t *peer_addr) {
    struct_message message;
    build_message(message, MSG_INIT, nullptr, 0);
    send_data(peer_addr, reinterpret_cast<const uint8_t *>(&message), sizeof(message));
}

void ESPNOWManager::send_new_peer_notification(const uint8_t *new_peer_addr, const uint8_t *recieved_mac) {
    struct_message message;
    build_message(message, MSG_NEW_PEER, new_peer_addr, 6);

    //Sending message to all peers except the new peer and the peer that sent the notification
    List<Peer*> &peers = peerManager->get_peers();
    for (size_t i = 0; i < peers.getSize(); ++i) {
        if (memcmp(peers[i]->getMac(), new_peer_addr, 6) != 0 && memcmp(peers[i]->getMac(), recieved_mac, 6) != 0) {
            send_data(peers[i]->getMac(), reinterpret_cast<const uint8_t *>(&message), sizeof(message));
        }
    }
}

void ESPNOWManager::send_known_peers_information(const uint8_t *peer_addr) {
    String peersJson = peerManager->exportPeersToJson();
    struct_message message;
    build_message(
        message,
        MSG_KNOWN_PEERS,
        reinterpret_cast<const uint8_t *>(peersJson.c_str()),
        peersJson.length() + 1
    );
    send_data(peer_addr, reinterpret_cast<const uint8_t *>(&message), sizeof(message));
}

void ESPNOWManager::send_health_check() {
    struct_message message;
    build_message(message, MSG_HEALTH_CHECK, nullptr, 0);
    send_to_all_peers(reinterpret_cast<const uint8_t *>(&message), sizeof(message), false);
}

void ESPNOWManager::send_audio_packet(uint8_t *audio_data, size_t length) {
    if (length > sizeof(struct_message::payload)) {
        return;
    }

    struct_message message;
    build_message(message, MSG_AUDIO, audio_data, length);
    send_to_all_peers(reinterpret_cast<const uint8_t *>(&message), sizeof(message));
}

void ESPNOWManager::forward_message(const struct_message *message, List<Peer*> excludePeers) {
    send_to_all_peers(reinterpret_cast<const uint8_t *>(message), sizeof(*message), true, excludePeers);
}
