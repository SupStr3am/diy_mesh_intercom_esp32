#include "MeshNetworkManager.h"
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include "Peer.h"
#include "PeerManager.h"
#include "ESPNOWManager.h"
#include "ESPNowKeys.h"

void MeshNetworkManager::init_network() {
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    uint8_t mac[6];
    esp_wifi_get_mac(WIFI_IF_STA, mac);

    Serial.printf("[Network] Device MAC Address: %02X:%02X:%02X:%02X:%02X:%02X\n", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

void MeshNetworkManager::send_broadcast_messages(PeerManager &peerManager) {
    const uint8_t broadcast_mac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

    esp_now_peer_info_t peerInfo = {};
    memcpy(peerInfo.peer_addr, broadcast_mac, 6);
    uint8_t primary_channel = 0;
    wifi_second_chan_t second_channel = WIFI_SECOND_CHAN_NONE;
    if (esp_wifi_get_channel(&primary_channel, &second_channel) == ESP_OK) {
        peerInfo.channel = primary_channel;
    } else {
        peerInfo.channel = 0;
    }
    peerInfo.ifidx = WIFI_IF_STA;
    peerInfo.encrypt = false; // Broadcast messages do not require encryption

    if (esp_now_add_peer(&peerInfo) != ESP_OK) {
        Serial.println("[ESPNOW] Failed to add peer");
    } else {
        Serial.println("[ESPNOW] Peer added successfully");
    }

    List<Peer*> &peers = peerManager.get_peers();
    while (peers.getSize() == 0) {
        Serial.println("[Network] No peers available, sending broadcast discovery.");

        ESPNOWManager::send_init(broadcast_mac);

        delay(5000); // Wait for 5 seconds before sending the next broadcast
    }

    Serial.println("[Network] Peers discovered, stopping broadcast discovery.");
    
}
