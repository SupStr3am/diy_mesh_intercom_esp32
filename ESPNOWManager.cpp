#include "ESPNOWManager.h"
#include <esp_now.h>
#include "PeerManager.h"
#include "Peer.h"
#include <List.hpp>
#include <WiFi.h>
#include <esp_wifi.h>
#include <cstring>
#include "ESPNowKeys.h"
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
    Serial.printf("[ESPNOW] Send callback for MAC: %02X:%02X:%02X:%02X:%02X:%02X - Status: %s\n", mac_addr[0], mac_addr[1], mac_addr[2], mac_addr[3], mac_addr[4], mac_addr[5], status == ESP_NOW_SEND_SUCCESS ? "Success" : "Fail");
    
    if (peerManager == nullptr) {
        Serial.println("[ESPNOW] PeerManager not initialized.");
        return;
    }
    Peer *peer = peerManager->getPeer(mac_addr);
    if (peer == nullptr) {
        Serial.println("[ESPNOW] Peer not found in PeerManager. Ignoring send status update.");
        return;
    }
    
    if (status != ESP_NOW_SEND_SUCCESS && peer->isInReach()) {
        Serial.println("[ESPNOW] Send failed, marking peer as unreachable.");
        peer->setReachable(false);
    } else if (status == ESP_NOW_SEND_SUCCESS && !peer->isInReach()) {
        Serial.println("[ESPNOW] Send succeeded, marking peer as reachable.");
        peer->setReachable(true);
    }
}

void ESPNOWManager::OnDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
    if (peerManager == nullptr) {
        Serial.println("[ESPNOW] PeerManager not initialized.");
        return;
    }

    const uint8_t* mac = info->src_addr;
    Serial.printf("[ESPNOW] Received data from MAC: %02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    Serial.printf(" - Data length: %d\n", len);

    if (len != static_cast<int>(sizeof(struct_message))) {
        Serial.printf("[ESPNOW] Invalid message length: %d (expected %u). Ignoring.\n", len, (unsigned int)sizeof(struct_message));
        return;
    }

    const struct_message *message = reinterpret_cast<const struct_message *>(incomingData);

    if (peerManager->getPeer(mac) == nullptr) {
        Serial.println("[ESPNOW] Peer not found in PeerManager, adding peer.");
        add_peer(mac);
        send_init(mac);
        send_new_peer_notification(mac, mac);
        send_known_peers_information(mac);
    }
    if (strncmp(message->message_type, MSG_AUDIO, sizeof(message->message_type)) == 0) {
        if (is_seen_audio_packet(message->sender_mac, message->timestamp)) {
            Serial.printf("[ESPNOW] Duplicate AUDIO packet ignored (sender=%02X:%02X:%02X:%02X:%02X:%02X, ts=%lu)\n",
                          message->sender_mac[0], message->sender_mac[1], message->sender_mac[2],
                          message->sender_mac[3], message->sender_mac[4], message->sender_mac[5],
                          static_cast<unsigned long>(message->timestamp));
            return;
        }
        remember_audio_packet(message->sender_mac, message->timestamp);
        
        if (audioManager != nullptr) {
            int16_t receivedData;
            if (len == sizeof(int16_t)) {
                memcpy(&receivedData, message->payload, sizeof(receivedData));
                
                Serial.printf("[ESPNOW] Received int16_t: %d\n", receivedData);
            } else {
                Serial.printf("[ESPNOW] Unexpected data length received: %d bytes\n", len);
            }
            audioManager->playAudio(&receivedData, sizeof(receivedData));
        } else {
            Serial.println("[ESPNOW] AudioManager not initialized.");
        }
        
        List<Peer*> excludePeers = List<Peer*>({peerManager->getPeer(mac)});
        forward_message(message, excludePeers);

    } else if (strncmp(message->message_type, MSG_INIT, sizeof(message->message_type)) == 0) {
        Serial.println("[ESPNOW] Received INIT message.");
    } else if (strncmp(message->message_type, MSG_HEALTH_CHECK, sizeof(message->message_type)) == 0) {
        Serial.printf("[ESPNOW] Received HEALTH_CHECK message from MAC: %02X:%02X:%02X:%02X:%02X:%02X\n", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        Peer *peer = peerManager->getPeer(mac);
        if (peer != nullptr) {
            peer->updateLastHealthCheck();
            if (!peer->isInReach()) {
                Serial.printf("[ESPNOW] Peer with MAC: %02X:%02X:%02X:%02X:%02X:%02X is now reachable.\n", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
                peer->setReachable(true);
            }
        } else {
            Serial.println("[ESPNOW] Peer not found in PeerManager");
        }
    } else if (strncmp(message->message_type, MSG_NEW_PEER, sizeof(message->message_type)) == 0) {
        Serial.println("[ESPNOW] Received NEW_PEER notification");
        const uint8_t *new_peer_mac = message->payload;

        if (peerManager->getPeer(new_peer_mac) != nullptr) {
            Serial.println("[ESPNOW] Peer already exists, skipping add and forwarding.");
            return;
        }

        add_peer(new_peer_mac);
        List<Peer*> excludePeers = List<Peer*>({peerManager->getPeer(mac)});
        excludePeers.add(peerManager->getPeer(new_peer_mac));
        forward_message(message, excludePeers);
    } else if (strncmp(message->message_type, MSG_KNOWN_PEERS, sizeof(message->message_type)) == 0) {
        Serial.println("[ESPNOW] Received KNOWN_PEERS information");
        char json_payload[sizeof(message->payload) + 1];
        memcpy(json_payload, message->payload, sizeof(message->payload));
        json_payload[sizeof(message->payload)] = '\0';
        String peers_json = String(json_payload);
        Serial.printf("[ESPNOW] Known peers JSON: %s\n", peers_json.c_str());
        List<Peer*> newPeers = PeerManager::readPeersFromJson(peers_json);
        for (size_t i = 0; i < newPeers.getSize(); ++i) {
            Peer *peer = newPeers[i];
            if (peerManager->getPeer(peer->getMac()) == nullptr) {
                add_peer(peer->getMac());
            }
        }
    }
    else {
        Serial.printf("[ESPNOW] Received unknown message type: %s\n", message->message_type);
    }
}
 
void ESPNOWManager::init_espnow(PeerManager &manager, AudioManager &audioManager) {
    // Store the PeerManager and AudioManager instances for the static methods
    ESPNOWManager::peerManager = &manager;
    ESPNOWManager::audioManager = &audioManager;
    Serial.println("[ESPNOW] Initializing ESP-NOW");

    
    if (esp_now_init() != ESP_OK) {
        Serial.println("[ESPNOW] Error initializing ESP-NOW");
        return;
    }
    Serial.println("[ESPNOW] ESP-NOW initialized successfully");

    esp_now_set_pmk((uint8_t *)PMK_KEY_STR);
    Serial.println("[ESPNOW] PMK set successfully");

    esp_now_register_send_cb(ESPNOWManager::OnDataSent);
    esp_now_register_recv_cb(ESPNOWManager::OnDataRecv);
}

void ESPNOWManager::add_peer(const uint8_t *peer_addr) {
    if (peerManager == nullptr) {
        Serial.println("[ESPNOW] PeerManager not initialized.");
        return;
    }

    uint8_t own_mac[6];
    esp_wifi_get_mac(WIFI_IF_STA, own_mac);

    if (peer_addr == nullptr) {
        Serial.println("[ESPNOW] Error: peer_addr is null.");
        return;
    }
    else if (memcmp(peer_addr, own_mac, 6) == 0) {
        Serial.println("[ESPNOW] Error: Cannot add own MAC address as a peer.");
        return;
    } else if (peerManager->getPeer(peer_addr) != nullptr) {
        Serial.println("[ESPNOW] Peer already exists, skipping add.");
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
    for (uint8_t i = 0; i < 16; i++) {
        peerInfo.lmk[i] = LMK_KEY_STR[i];
    }
    peerInfo.encrypt = true;


    if (esp_now_add_peer(&peerInfo) != ESP_OK) {
        Serial.println("[ESPNOW] Failed to add peer");
    } else {
        Serial.println("[ESPNOW] Peer added successfully");
    }
}

void ESPNOWManager::send_data(const uint8_t *peer_addr, const uint8_t *data, size_t length) {
    Serial.printf("[ESPNOW] Sending Data to %02X:%02X:%02X:%02X:%02X:%02X - Data length: %u\n",
                  peer_addr[0], peer_addr[1], peer_addr[2],
                  peer_addr[3], peer_addr[4], peer_addr[5],
                  (unsigned int)length);
    esp_err_t result = esp_now_send(peer_addr, data, length);
    if (result == ESP_OK) {
        Serial.println("[ESPNOW] Data sent successfully");
    } else {
        Serial.printf("[ESPNOW] Error sending data: %d\n", result);
    }
}

void ESPNOWManager::send_to_all_peers(const uint8_t *data, size_t length, bool onlyReachable, List<Peer*> excludePeers) {
    if (peerManager == nullptr) {
        Serial.println("[ESPNOW] PeerManager not initialized.");
        return;
    }

    Serial.printf("[ESPNOW] Sending data to all peers - Data length: %u\n", (unsigned int)length);
    List<Peer*> &peers = peerManager->get_peers();
    int peerCount = peers.getSize();
    for (size_t i = 0; i < peerCount; ++i) {
        if (onlyReachable && !peers[i]->isInReach()) {
            Serial.printf("[ESPNOW] Skipping unreachable peer: %02X:%02X:%02X:%02X:%02X:%02X\n", peers[i]->getMac()[0], peers[i]->getMac()[1], peers[i]->getMac()[2], peers[i]->getMac()[3], peers[i]->getMac()[4], peers[i]->getMac()[5]);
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
                Serial.printf("[ESPNOW] Skipping excluded peer: %02X:%02X:%02X:%02X:%02X:%02X\n", peers[i]->getMac()[0], peers[i]->getMac()[1], peers[i]->getMac()[2], peers[i]->getMac()[3], peers[i]->getMac()[4], peers[i]->getMac()[5]);
                continue;
            }
        }
        send_data(peers[i]->getMac(), data, length);
    }
}

void ESPNOWManager::send_init(const uint8_t *peer_addr) {
    struct_message message;
    build_message(message, MSG_INIT, nullptr, 0);
    Serial.printf("[ESPNOW] Sending INIT message to peer: %02X:%02X:%02X:%02X:%02X:%02X\n",
                  peer_addr[0], peer_addr[1], peer_addr[2],
                  peer_addr[3], peer_addr[4], peer_addr[5]);
    send_data(peer_addr, reinterpret_cast<const uint8_t *>(&message), sizeof(message));
}

void ESPNOWManager::send_new_peer_notification(const uint8_t *new_peer_addr, const uint8_t *recieved_mac) {
    if (peerManager == nullptr) {
        Serial.println("[ESPNOW] PeerManager not initialized.");
        return;
    }

    struct_message message;
    build_message(message, MSG_NEW_PEER, new_peer_addr, 6);

    //Sending message to all peers except the new peer and the peer that sent the notification
    Serial.printf("[ESPNOW] Sending NEW_PEER notification for MAC: %02X:%02X:%02X:%02X:%02X:%02X to all peers except the new peer and the sender\n",
                  new_peer_addr[0], new_peer_addr[1], new_peer_addr[2],
                  new_peer_addr[3], new_peer_addr[4], new_peer_addr[5]);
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
    Serial.printf("[ESPNOW] Sending KNOWN_PEERS information to %02X:%02X:%02X:%02X:%02X:%02X - Data length: %u\n",
                  peer_addr[0], peer_addr[1], peer_addr[2],
                  peer_addr[3], peer_addr[4], peer_addr[5],
                  (unsigned int)sizeof(message));
    send_data(peer_addr, reinterpret_cast<const uint8_t *>(&message), sizeof(message));
}

void ESPNOWManager::send_health_check() {
    struct_message message;
    build_message(message, MSG_HEALTH_CHECK, nullptr, 0);
    Serial.printf("[ESPNOW] Sending HEALTH_CHECK message to all peers\n");
    send_to_all_peers(reinterpret_cast<const uint8_t *>(&message), sizeof(message), false);
}

void ESPNOWManager::send_audio_packet(int16_t *audio_data, size_t length) {
    if (length > sizeof(struct_message::payload)) {
        Serial.printf("[ESPNOW] Audio packet size exceeds maximum payload size: %u bytes\n", (unsigned int)sizeof(struct_message::payload));
        return;
    }

    struct_message message;
    build_message(message, MSG_AUDIO, reinterpret_cast<const uint8_t *>(audio_data), length);
    Serial.printf("[ESPNOW] Sending AUDIO to all peers - Data length: %u\n", (unsigned int)sizeof(message));
    send_to_all_peers(reinterpret_cast<const uint8_t *>(&message), sizeof(message));
}

void ESPNOWManager::forward_message(const struct_message *message, List<Peer*> excludePeers) {
    if (peerManager == nullptr) {
        Serial.println("[ESPNOW] PeerManager not initialized.");
        return;
    }

    Serial.printf("[ESPNOW] Forwarding message of type: %s to all peers\n", message->message_type);
    send_to_all_peers(reinterpret_cast<const uint8_t *>(message), sizeof(*message), true, excludePeers);
}
