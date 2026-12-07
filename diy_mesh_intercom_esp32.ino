#include <Arduino.h>
#include "Config.h"
#include "AudioManager.h"
#include "MeshManager.h"
#include "HardwareControls.h"
#include "SoundEffects.h"
#include "WebDashboard.h"
#include "FirmwareUpdater.h"
#include "DeviceSettings.h"

TaskHandle_t g_audioTaskHandle = nullptr;
TaskHandle_t g_audioRxTaskHandle = nullptr;

MeshManager meshManager;
AudioManager audioManager(meshManager);
HardwareControls hardwareControls;
WebDashboard webDashboard;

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

    if (DeviceSettings::provisionLocal()) {
        FirmwareUpdater::checkAtStartup(hardwareControls);
    } else {
        Serial.println("OTA: local provisioning failed; update check skipped");
    }

    if (!meshManager.init()) {
        Serial.println("MeshManager initialization failed.");
        while (true) {
            delay(1000);
        }
    }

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
        TX_TASK_STACK_BYTES,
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
        RX_TASK_STACK_BYTES,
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
    if (hardwareControls.takeWebToggleRequest()) {
        if (webDashboard.toggle(hardwareControls, meshManager) && webDashboard.isEnabled()) {
            hardwareControls.flashWebEnabled();
        }
    }
    webDashboard.update(hardwareControls);
    const bool muted = hardwareControls.isMicMuted();
    if (muted != lastMuteState) {
        lastMuteState = muted;
        SoundEffects::play(muted ? SoundEffects::Effect::Mute : SoundEffects::Effect::Unmute);
    } else if (startupSoundPending && millis() - audioReadyTime >= STARTUP_SOUND_DELAY_MS) {
        startupSoundPending = false;
        SoundEffects::play(SoundEffects::Effect::Startup);
    }
    if (hardwareControls.takeLowBatteryWarning()) {
        SoundEffects::play(SoundEffects::Effect::BatteryWarning);
    }

    if (millis() - lastHealthMessageTime >= HEALTH_MESSAGE_INTERVAL_MS) {
        lastHealthMessageTime = millis();
        meshManager.sendHealthMessage();
    }
    
    if (millis() - lastLSAMessageTime >= LSA_MESSAGE_INTERVAL_MS) {
        lastLSAMessageTime = millis();
        meshManager.sendLSAMessage(hardwareControls);
    }

    if (millis() - lastDirectPeerMaintenanceTime >= DIRECT_PEER_MAINTENANCE_INTERVAL_MS) {
        lastDirectPeerMaintenanceTime = millis();
        meshManager.maintainDirectPeers();
    }

    // Let the audio capture task use the shared core between control checks.
    delay(1);
}