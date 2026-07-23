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

TaskHandle_t TaskHandle = NULL;

void setup() {
  Serial.begin(115200);
  while(!Serial) { delay(10); }
  
  delay(1500);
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

//==========================================
// Record and Send Audio Task
//==========================================

void recordAndSendAudio(void * pvParameters) {
  while (true) {
    loopTime = millis();
    size_t audioBytes = 0;
    uint8_t* audioData = audioManager.recordAudio(audioBytes);
    espnowManager.send_audio_packet(audioData, audioBytes);

    vTaskDelay(pdMS_TO_TICKS(10)); // Adjust the delay as needed
  }
}

void loop() {
  loopTime = millis();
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
          // Start the audio recording and sending task
          xTaskCreatePinnedToCore(
            recordAndSendAudio, // Function name
            "Record and Send Audio",         // Text name
            10000,              // Stack size
            NULL,               // Parameter
            1,                  // Priority
            &TaskHandle,       // Task handle reference
            1                   // Core ID (0 or 1)
          );
      }
      lastBroadcastSent = millis();}
  }
  

  //==========================================
  // Normal Operation
  //==========================================

  else {

    if (sizeof(AudioManager::outputAudioBuffer) > AudioManager::getAudioBufferSamples() / 2) {
      uint8_t outputAudioData[AudioManager::getAudioBufferSamples() / 2] = {};
      audioManager.getfromOutputBuffer(outputAudioData, sizeof(outputAudioData));
      audioManager.playAudio(outputAudioData, sizeof(outputAudioData));
    }

    /*
    if (millis() - lastHealthSent > 1000){
      espnowManager.send_health_check();
      lastHealthSent = millis();
    }
    */

    delay(10);

    //Serial.printf("[DEBUG] Loop time: %lu ms\n", millis() - loopTime);
    count++;
  }
}