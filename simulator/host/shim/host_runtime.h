// Host runtime used by the Arduino/ESP32 shim headers.
// Lets the real firmware sources run as a normal Windows process.
// The simulator talks to the process over a line based protocol on stdin/stdout.
#pragma once

#include <cstddef>
#include <cstdint>

// Serialized writes of one protocol line to stdout.
void host_send_line(const char* line);

// Cooperative scheduler: only one simulated task runs at a time.
// Every blocking call must release the lock for the time it waits.
void host_cpu_acquire();
void host_cpu_release();
void host_block_ms(uint32_t ms);
void host_sleep_us(uint32_t us);

uint32_t host_millis();

// Pins and ADC
int host_pin_read(int pin);
void host_set_input_pin(int pin, int value);
void host_pin_write(int pin, int value);
uint32_t host_adc_millivolts(int pin);
void host_set_adc_millivolts(int pin, uint32_t millivolts);
void host_start_wifi();
bool host_wifi_started();
bool host_decoder_init_allowed();

// ESP-NOW
typedef void (*host_recv_cb_t)(const uint8_t* src_mac, const uint8_t* data, int len);
void host_set_recv_cb(host_recv_cb_t cb);
bool host_peer_registered(const uint8_t* mac);
bool host_peer_add(const uint8_t* mac);
bool host_peer_del(const uint8_t* mac);
int host_espnow_send(const uint8_t* mac, const uint8_t* data, size_t len);

// Identity / simulated audio source
void host_set_mac(const uint8_t* mac);
void host_get_mac(uint8_t* mac);
void host_set_tone_hz(double hz);
int host_i2s_read(void* dest, size_t size, size_t* bytes_read);
int host_i2s_write(const void* src, size_t size, size_t* bytes_written);

// Starts the stdin reader and network delivery threads.
void host_start(uint32_t seed);
