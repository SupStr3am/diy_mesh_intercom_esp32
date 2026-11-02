// ESP-NOW shim. Frames are exchanged with the simulator, which decides
// which devices can hear each other based on the editable topology.
#pragma once

#include "Arduino.h"

#define ESP_NOW_MAX_DATA_LEN 250
#define ESP_NOW_MAX_PEERS 20

typedef struct {
    int unused;
} wifi_pkt_rx_ctrl_t;

typedef struct {
    uint8_t* src_addr;
    uint8_t* des_addr;
    wifi_pkt_rx_ctrl_t* rx_ctrl;
} esp_now_recv_info_t;

typedef struct {
    uint8_t peer_addr[6];
    uint8_t lmk[16];
    uint8_t channel;
    int ifidx;
    bool encrypt;
    void* priv;
} esp_now_peer_info_t;

typedef void (*esp_now_recv_cb_t)(const esp_now_recv_info_t* info, const uint8_t* data, int len);

esp_err_t esp_now_init();
esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t cb);
esp_err_t esp_now_add_peer(const esp_now_peer_info_t* peer);
esp_err_t esp_now_del_peer(const uint8_t* peer_addr);
esp_err_t esp_now_send(const uint8_t* peer_addr, const uint8_t* data, size_t len);
