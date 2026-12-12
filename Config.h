#include <Arduino.h>
#include <Wire.h>
#include "driver/i2s.h"
#include <stddef.h>

#ifndef CONFIG_H
#define CONFIG_H

// ============================================================
// HARDWARE CONFIGURATION
// ============================================================

static constexpr int PIN_SDA = 21;
static constexpr int PIN_SCL = 22;
static constexpr int PIN_MCLK = 0;
static constexpr int PIN_BCLK = 18;
static constexpr int PIN_LRCLK = 25;
static constexpr int PIN_I2S_OUT = 33;
static constexpr int PIN_I2S_IN = 26;

// ============================================================
// HARDWARE CONTROLS CONFIGURATION (rotary encoder, mute button, LEDs, battery)
// ============================================================

static constexpr int PIN_ENCODER_CLK = 34;
static constexpr int PIN_ENCODER_DT = 35;
static constexpr int PIN_ENCODER_SW = 32;
static constexpr int PIN_MUTE_BUTTON = 13;
static constexpr int PIN_LED_1 = 12;
static constexpr int PIN_LED_2 = 14;
static constexpr int PIN_LED_3 = 27;
static constexpr int PIN_BATTERY_ADC = 39;

static constexpr int MIN_VOLUME = 0;
static constexpr int MAX_VOLUME = 60;
static constexpr int DEFAULT_VOLUME = 20;

static constexpr int MAX_LED_BRIGHTNESS = 256;
static constexpr unsigned long BUTTON_DEBOUNCE_MS = 5;
static constexpr unsigned long MULTI_PRESS_WINDOW_MS = 2000; // Max gap between encoder presses of one sequence.
static constexpr unsigned long WEB_TOGGLE_HOLD_MS = 5000;
static constexpr unsigned long SETTINGS_RESET_HOLD_MS = 10000;
static constexpr unsigned long RESET_LED_DURATION_MS = 2000;
static constexpr unsigned long RESET_LED_HALF_PERIOD_MS = 100;
static constexpr unsigned long VOLUME_VIEW_MS = 5000;       // Volume mode timeout after entering it.
static constexpr unsigned long VOLUME_ACTIVE_MS = 2000;     // Volume mode timeout after the last encoder turn.
static constexpr uint8_t MIN_TALK_GROUP = 1;
static constexpr uint8_t MAX_TALK_GROUP = 3;
static constexpr uint8_t DEFAULT_TALK_GROUP = 1;
static constexpr unsigned long TALK_GROUP_BLINK_MS = 500;
static constexpr unsigned long BATTERY_SHOW_MS = 5000;
static constexpr float BATTERY_DIVIDER_R1_OHMS = 27000.0f;
static constexpr float BATTERY_DIVIDER_R2_OHMS = 10000.0f;
static constexpr float BATTERY_MAX_VOLTAGE = 4.15f;
static constexpr float BATTERY_MIN_VOLTAGE = 3.40f;
static constexpr float BATTERY_DIVIDER_RATIO = (BATTERY_DIVIDER_R1_OHMS + BATTERY_DIVIDER_R2_OHMS) / BATTERY_DIVIDER_R2_OHMS;
static constexpr unsigned long BATTERY_SAMPLE_INTERVAL_MS = 5000;
static constexpr int LOW_BATTERY_SOUND_PERCENT = 10;
static constexpr int CRITICAL_BATTERY_PERCENT = 5;
static constexpr unsigned long CRITICAL_BATTERY_BLINK_HALF_PERIOD_MS = 500;

// ============================================================
// AUDIO CONFIGURATION
// ============================================================

static constexpr int AUDIO_MULTIPLIER = 2;

static constexpr uint8_t ES8388_ADDRESS = 0x10;
static constexpr i2s_port_t I2S_PORT = I2S_NUM_0;
static constexpr uint32_t SAMPLE_RATE = 24000;
static constexpr uint8_t I2S_CHANNELS = 2;

// Thresholds are mean absolute PCM levels before software microphone gain.
// The defaults are provisional; tune with the actual headset and environment.
static constexpr bool MIC_EXPANDER_ENABLED = true;
static constexpr uint16_t MIC_EXPANDER_OPEN_LEVEL = 467;
static constexpr uint16_t MIC_EXPANDER_CLOSE_LEVEL = 234;
static constexpr uint16_t MIC_EXPANDER_MIN_GAIN_Q15 = 8220; // Approximately -12 dB.
static constexpr uint32_t MIC_EXPANDER_HOLD_MS = 200;
static constexpr uint32_t MIC_EXPANDER_ATTACK_MS = 5;
static constexpr uint32_t MIC_EXPANDER_RELEASE_MS = 250;
static_assert(MIC_EXPANDER_CLOSE_LEVEL > 0 &&
              MIC_EXPANDER_CLOSE_LEVEL < MIC_EXPANDER_OPEN_LEVEL &&
              MIC_EXPANDER_OPEN_LEVEL <= 32768, "Invalid microphone expander thresholds");
static_assert(MIC_EXPANDER_MIN_GAIN_Q15 <= 32768, "Invalid microphone expander gain");
static_assert(SAMPLE_RATE * MIC_EXPANDER_ATTACK_MS / 1000 > 0 &&
              SAMPLE_RATE * MIC_EXPANDER_RELEASE_MS / 1000 > 0,
              "Microphone expander ramps must have at least one sample");

static constexpr uint8_t OPUS_CHANNELS = 1;
static constexpr uint8_t OPUS_FRAME_DURATION_MS = 40;
static constexpr size_t OPUS_FRAME_SAMPLES = (SAMPLE_RATE * OPUS_FRAME_DURATION_MS) / 1000;
static constexpr size_t AUDIO_BUFFER_SAMPLES = OPUS_FRAME_SAMPLES * I2S_CHANNELS;
static constexpr int OPUS_BITRATE = 32000;
// Match the loopback's maximum Opus payload, including variable bitrate peaks.
static constexpr size_t OPUS_PACKET_CAPACITY = 219;
static constexpr uint8_t TX_TASK_CORE = 1;
static constexpr uint8_t RX_TASK_CORE = 0;
// ESP32 FreeRTOS stack sizes are in bytes; retain headroom above measured Opus usage.
static constexpr uint32_t TX_TASK_STACK_BYTES = 28672;
static constexpr uint32_t RX_TASK_STACK_BYTES = 20480;
static constexpr unsigned long STARTUP_SOUND_DELAY_MS = 250;

static constexpr int RX_JITTER_WARMUP_PACKETS = 2;
static constexpr int RX_RING_SLOTS = 12;
static constexpr uint8_t RX_PLC_MAX_FRAMES = 3; // Concealment frames generated after the last packet of a talker.
// Queued packets above the maximum are dropped down to the target, which bounds latency after bursts.
static constexpr int RX_JITTER_MAX_PACKETS = 5;
static constexpr int RX_JITTER_TARGET_PACKETS = 2;
static_assert(RX_JITTER_TARGET_PACKETS >= RX_JITTER_WARMUP_PACKETS &&
              RX_JITTER_MAX_PACKETS > RX_JITTER_TARGET_PACKETS &&
              RX_JITTER_MAX_PACKETS < RX_RING_SLOTS, "Invalid jitter buffer limits");
// An Opus decoder costs about 20 KB of heap; talkers that stay silent this long release theirs.
static constexpr unsigned long RX_DECODER_IDLE_MS = 3000;
// Do not transmit while the microphone expander has been closed (background noise only).
#ifndef TX_SILENCE_SUPPRESSION_ENABLED
#define TX_SILENCE_SUPPRESSION_ENABLED 1
#endif
static constexpr bool TX_SILENCE_SUPPRESSION = TX_SILENCE_SUPPRESSION_ENABLED != 0;

// ============================================================
// ESPNOW / MESH CONFIGURATION
// ============================================================

typedef struct {
    uint8_t bytes[6];
} mac_addr;

static constexpr uint8_t BROADCAST_MAC[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static constexpr uint8_t TTL = 5;
extern mac_addr DEVICE_MAC; // Set to the device's actual MAC address at runtime (defined in MeshManager.cpp).
static constexpr int MAX_LSA_PEERS = 39; // Max direct peers advertised within the ESP-NOW payload limit.
// Any frame heard from a neighbour refreshes it, so this only needs to ride out brief radio gaps.
static constexpr unsigned long DIRECT_PEER_TIMEOUT_MS = 3000;
static constexpr unsigned long HEALTH_MESSAGE_INTERVAL_MS = 500;
static constexpr unsigned long LSA_MESSAGE_INTERVAL_MS = 5000;
static constexpr unsigned long LSA_STATUS_STALE_MS = 30000;
static constexpr unsigned long DIRECT_PEER_MAINTENANCE_INTERVAL_MS = 1000;

typedef struct {
    uint8_t source_mac[6];
    uint8_t destination_mac[6];
    uint16_t sequence;
    uint8_t ttl;
    uint8_t packetBytes;
    uint8_t payload[OPUS_PACKET_CAPACITY];
    uint8_t talkGroup;
    uint8_t protocol;
} struct_message;

static constexpr uint8_t AUDIO_PROTOCOL_VERSION = 1;
static constexpr size_t LEGACY_AUDIO_MESSAGE_SIZE =
    (offsetof(struct_message, talkGroup) + alignof(struct_message) - 1) /
    alignof(struct_message) * alignof(struct_message);
static_assert(sizeof(struct_message) != LEGACY_AUDIO_MESSAGE_SIZE,
              "Talk-group audio must not be mistaken for legacy audio");

struct RxMessageSlot {
    struct_message msg;
    bool full;
};

typedef struct {
    uint8_t source_mac[6];
    uint8_t sequence;
    uint8_t peer_count;
    int8_t battery;
    uint8_t output_volume;
    uint8_t mic_volume;
    uint8_t muted;
    uint8_t talk_group;
    mac_addr direct_peers[MAX_LSA_PEERS];
} lsa_message;

typedef struct {
    uint8_t source_mac[6];
    uint8_t sequence;
} health_message;

// The receive callback tells message types apart by their length.
static_assert(sizeof(struct_message) != sizeof(lsa_message) &&
              sizeof(struct_message) != sizeof(health_message) &&
              sizeof(lsa_message) != sizeof(health_message),
              "ESP-NOW message types must have distinct sizes");
static_assert(sizeof(struct_message) <= 250, "ESP-NOW payload limit is 250 bytes");
static_assert(sizeof(lsa_message) <= 250, "LSA exceeds the ESP-NOW payload limit");
static_assert(MAX_LSA_PEERS >= 20, "LSAs must support at least 20 direct peers");

#endif