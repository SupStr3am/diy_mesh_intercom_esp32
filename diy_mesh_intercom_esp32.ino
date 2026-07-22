#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include "Peer.h"
#include "PeerManager.h"
#include "MeshNetworkManager.h"
#include "ESPNOWManager.h"
#include "AudioManager.h"

PeerManager peerManager;
MeshNetworkManager network;
ESPNOWManager espnowManager;
AudioManager audioManager;

unsigned long lastDebugMessage;
unsigned long lastHealthSent;
unsigned long loopTime;
unsigned long count  = 0;
bool searchingNetworkPhase = true;
unsigned long lastBroadcastSent;

void setup() {
  Serial.begin(115200);
  while(!Serial) { delay(10); }
  
  delay(1500); //ToDo: reduce
  Serial.println("\n=============================================");
  Serial.println("            ESP32 DIY Intercom Mesh           ");
  Serial.println("==============================================");
  
  audioManager = AudioManager();

  network.init_network();
  espnowManager.init_espnow(peerManager, audioManager);
  audioManager.init();

  
  lastDebugMessage = millis();
  lastHealthSent = millis();
  loopTime = millis();
  lastBroadcastSent = millis();

  network.add_broadcast_peer();
}

void loop() {
  //==========================================
  // Start Sequence
  //==========================================

  if (searchingNetworkPhase) {
    if (millis() - lastBroadcastSent >= 5000) {
      if (peerManager.getPeerCount() == 0) {
          Serial.println("[Network] No peers available, sending broadcast discovery.");
          ESPNOWManager::send_init(MeshNetworkManager::broadcast_mac);
      } else {
          Serial.println("[Network] Peers found, exiting discovery phase.");
          searchingNetworkPhase = false;
      }
      lastBroadcastSent = millis();}
  }
  

  //==========================================
  // Normal Operation
  //==========================================

  else {
    size_t audioBytes = 0;
    uint8_t* audioData = audioManager.recordAudio(audioBytes);
    if (count % 1 == 0) {
      espnowManager.send_audio_packet(audioData, audioBytes);
    }

    /*
    if (millis() - lastHealthSent > 1000){
      espnowManager.send_health_check();
      lastHealthSent = millis();
    }
    if (millis() - lastDebugMessage > 1000){
      Serial.println("[DEBUG] " + peerManager.exportPeersToJson());
      lastDebugMessage = millis();
    }
    */

    //delay(10);

    Serial.printf("[DEBUG] Loop time: %lu ms | Audio bytes: %u\n", millis() - loopTime, (unsigned int)audioBytes);
    loopTime = millis();
    count++;
  }
}