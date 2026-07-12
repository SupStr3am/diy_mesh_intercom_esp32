#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include "Peer.h"
#include "PeerManager.h"
#include "MeshNetworkManager.h"
#include "ESPNOWManager.h"

PeerManager peerManager;
MeshNetworkManager network;
ESPNOWManager espnowManager;

unsigned long lastDebugMessage;
unsigned long lastHealthSent;

void setup() {
  Serial.begin(115200);
  while(!Serial) { delay(10); }
  
  delay(1500);
  Serial.println("\n=============================================");
  Serial.println("            ESP32 DIY Intercom Mesh           ");
  Serial.println("==============================================");
  
  network.init_network();
  espnowManager.init_espnow(peerManager);

  
  lastDebugMessage = millis();
  lastHealthSent = millis();
  
  network.send_broadcast_messages(peerManager);
}

void loop() {

  if (millis() - lastHealthSent > 1000){
    espnowManager.send_health_check();
    lastHealthSent = millis();
  }
  
  if (millis() - lastDebugMessage > 1000){
    Serial.println("[DEBUG] " + peerManager.exportPeersToJson());
    lastDebugMessage = millis();
  }
}
