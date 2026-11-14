#include <Arduino.h>
#include "Config.h"
#include "AudioManager.h"
#include "MeshManager.h"
#include "HardwareControls.h"
#include "SoundEffects.h"

TaskHandle_t g_audioTaskHandle = nullptr;
TaskHandle_t g_audioRxTaskHandle = nullptr;

MeshManager meshManager;
AudioManager audioManager;
HardwareControls hardwareControls;

unsigned long lastHealthMessageTime = 0;
unsigned long lastLSAMessageTime = 0;
unsigned long lastDirectPeerMaintenanceTime = 0;
bool lastMuteState = false;
unsigned long audioReadyTime = 0;
bool startupSoundPending = true;

void audioTxTask(void *parameter)
{
    (void)parameter;

    while (true)
    {
        audioManager.processTxAudio();
    }
}

void audioRxTask(void *parameter)
{
    (void)parameter;

    TickType_t lastWake = xTaskGetTickCount();
    const TickType_t frameTicks = pdMS_TO_TICKS(OPUS_FRAME_DURATION_MS);

    while (true)
    {
        audioManager.processRxAudio();
        vTaskDelayUntil(&lastWake, frameTicks);
    }
}

void setup() {
    Serial.begin(115200);
    hardwareControls.init();
    lastMuteState = hardwareControls.isMicMuted();
    delay(1000);

    Serial.println();
    Serial.println("ESP32 + ES8388 Intercom Mesh");

    meshManager = MeshManager();
    if (!meshManager.init()) {
        Serial.println("MeshManager initialization failed.");
        while (true) {
            delay(1000);
        }
    }

    audioManager = AudioManager(meshManager);
    audioManager.setHardwareControls(&hardwareControls);
    if (!audioManager.init()) {
        Serial.println("AudioManager initialization failed.");
        while (true) {
            delay(1000);
        }
    }

    // Capture + encode + send runs in a dedicated task.
    BaseType_t taskCreated = xTaskCreatePinnedToCore(
        audioTxTask,
        "audioTxTask",
        32768,
        nullptr,
        1,
        &g_audioTaskHandle,
        TX_TASK_CORE
    );

    if (taskCreated != pdPASS) {
        Serial.println("Audio task creation failed.");

        while (true) {
            delay(1000);
        }
    }

    // Decode + playback also runs in its own task so loopTask stack
    // stays small and does not trip stack canary on packet receive.
    taskCreated = xTaskCreatePinnedToCore(
        audioRxTask,
        "audioRxTask",
        32768,
        nullptr,
        1,
        &g_audioRxTaskHandle,
        RX_TASK_CORE
    );

    if (taskCreated != pdPASS) {
        Serial.println("Audio RX task creation failed.");

        while (true) {
            delay(1000);
        }
    }

    audioReadyTime = millis();
    Serial.println("ESP-NOW audio running.\n");
    lastDirectPeerMaintenanceTime = millis();
    lastHealthMessageTime = millis();
    lastLSAMessageTime = millis();
}

void loop() {
    hardwareControls.update();
    const bool muted = hardwareControls.isMicMuted();
    if (muted != lastMuteState) {
        lastMuteState = muted;
        SoundEffects::play(muted ? SoundEffects::Effect::Mute : SoundEffects::Effect::Unmute);
    } else if (startupSoundPending && millis() - audioReadyTime >= STARTUP_SOUND_DELAY_MS) {
        startupSoundPending = false;
        SoundEffects::play(SoundEffects::Effect::Startup);
    }

    if (millis() - lastHealthMessageTime >= HEALTH_MESSAGE_INTERVAL_MS) {
        lastHealthMessageTime = millis();
        meshManager.sendHealthMessage();
    }
    
    if (millis() - lastLSAMessageTime >= LSA_MESSAGE_INTERVAL_MS) {
        lastLSAMessageTime = millis();
        meshManager.sendLSAMessage();
    }

    if (millis() - lastDirectPeerMaintenanceTime >= DIRECT_PEER_MAINTENANCE_INTERVAL_MS) {
        lastDirectPeerMaintenanceTime = millis();
        meshManager.maintainDirectPeers();
    }

    // Let the audio capture task use the shared core between control checks.
    delay(1);
}