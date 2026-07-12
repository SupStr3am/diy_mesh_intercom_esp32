#ifndef ESPNOW_MANAGER_H
#define ESPNOW_MANAGER_H

#include <Arduino.h>
#include <esp_now.h>
#include "PeerManager.h"
#include "AudioManager.h"

// Fixed-size message envelope for all ESP-NOW traffic in this project.
// Keep the packed struct at or below ESP_NOW_MAX_DATA_LEN.
typedef struct __attribute__((packed)) struct_message {
    uint8_t sender_mac[6];
    uint32_t timestamp;
    char message_type[16];
    uint8_t payload[220];
} struct_message;

static_assert(sizeof(struct_message) <= ESP_NOW_MAX_DATA_LEN, "struct_message exceeds ESP-NOW payload limit");

class ESPNOWManager {
    private:
        static PeerManager *peerManager;
        static AudioManager *audioManager;
    public:
        static void OnDataSent(const wifi_tx_info_t *tx_info, esp_now_send_status_t status);
        static void OnDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len);
        static void init_espnow(PeerManager &peerManager, AudioManager &audioManager);
        static void add_peer(const uint8_t *peer_addr);
        static void send_data(const uint8_t *peer_addr, const uint8_t *data, size_t length);
        static void send_to_all_peers(const uint8_t *data, size_t length, bool onlyReachable = true, List<Peer*> excludePeers = List<Peer*>());
        static void send_init(const uint8_t *peer_addr);
        static void send_new_peer_notification(const uint8_t *new_peer_addr, const uint8_t *recieved_mac);
        static void send_known_peers_information(const uint8_t *peer_addr);
        static void send_health_check();
        static void send_audio_packet(const uint8_t *audio_data, size_t length);
        static void forward_message(const struct_message *message, List<Peer*> excludePeers = List<Peer*>());
};

#endif