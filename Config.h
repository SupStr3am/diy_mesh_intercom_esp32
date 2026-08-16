#include <Arduino.h>
#include <Wire.h>
#include "driver/i2s.h"
#include <List.hpp>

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
// AUDIO CONFIGURATION
// ============================================================

static constexpr uint8_t ES8388_ADDRESS = 0x10;
static constexpr i2s_port_t I2S_PORT = I2S_NUM_0;
static constexpr uint32_t SAMPLE_RATE = 24000;
static constexpr uint8_t I2S_CHANNELS = 2;

static constexpr uint8_t OPUS_CHANNELS = 1;
static constexpr uint8_t OPUS_FRAME_DURATION_MS = 40;
static constexpr size_t OPUS_FRAME_SAMPLES = (SAMPLE_RATE * OPUS_FRAME_DURATION_MS) / 1000;
static constexpr size_t AUDIO_BUFFER_SAMPLES = OPUS_FRAME_SAMPLES * I2S_CHANNELS;
static constexpr int OPUS_BITRATE = 32000;
static constexpr size_t OPUS_PACKET_CAPACITY = 400;
static constexpr uint8_t TX_TASK_CORE = 1;
static constexpr uint8_t RX_TASK_CORE = 0;

static constexpr int RX_JITTER_WARMUP_PACKETS = 2;
static constexpr int RX_RING_SLOTS = 12;

// ============================================================
// ESPNOW / MESH CONFIGURATION
// ============================================================

typedef struct {
    uint8_t bytes[6];
} mac_addr;

static constexpr uint8_t BROADCAST_MAC[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static constexpr uint8_t TTL = 5;
static mac_addr DEVICE_MAC; // This will be set to the device's actual MAC address at runtime.
static constexpr unsigned long DIRECT_PEER_TIMEOUT_MS = 2000;
static constexpr unsigned long HEALTH_MESSAGE_INTERVAL_MS = 500;
static constexpr unsigned long LSA_MESSAGE_INTERVAL_MS = 5000;
static constexpr unsigned long DIRECT_PEER_MAINTENANCE_INTERVAL_MS = 1000;

typedef struct {
    uint8_t source_mac[6];
    uint8_t destination_mac[6];
    uint16_t sequence;
    uint8_t ttl;
    uint8_t packetBytes;
    uint8_t payload[200];
} struct_message;

struct RxMessageSlot {
    struct_message msg;
    bool full;
};

typedef struct {
    uint8_t source_mac[6];
    uint8_t sequence;
    List<mac_addr> direct_peers;
} lsa_message;

typedef struct {
    uint8_t source_mac[6];
    uint8_t sequence;
} health_message;

#endif