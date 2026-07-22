#include "MeshNetworkManager.h"
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include "Peer.h"
#include "PeerManager.h"
#include "ESPNOWManager.h"
#include "ESPNowKeys.h"

uint8_t MeshNetworkManager::broadcast_mac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

void MeshNetworkManager::init_network() {
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    uint8_t mac[6];
    esp_wifi_get_mac(WIFI_IF_STA, mac);
    esp_wifi_set_ps(WIFI_PS_NONE);

    const uint8_t CHANNEL = 6; 
    esp_err_t err = esp_wifi_set_channel(CHANNEL, WIFI_SECOND_CHAN_NONE);
    if (err != ESP_OK) {
        Serial.printf("[Network] set_channel failed: %d\n", err);
    }

    uint8_t primary = 0;
    wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
    if (esp_wifi_get_channel(&primary, &second) == ESP_OK) {
        Serial.printf("[Network] Home channel: %u\n", primary);
    }

    Serial.printf("[Network] Device MAC Address: %02X:%02X:%02X:%02X:%02X:%02X\n", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

void MeshNetworkManager::add_broadcast_peer() {
    esp_now_peer_info_t peerInfo = {};
    memcpy(peerInfo.peer_addr, broadcast_mac, 6);
    peerInfo.channel = 6;
    peerInfo.ifidx = WIFI_IF_STA;
    peerInfo.encrypt = false;

    if (esp_now_add_peer(&peerInfo) != ESP_OK) {
        Serial.println("[MeshNetworkManager] Failed to add Broadcast peer");
    } else {
        Serial.println("[MeshNetworkManager] Broadcast peer added successfully");
    }
}
