// Minimal Arduino-ESP32 API shim for running the firmware on the host.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "host_runtime.h"

#define HIGH 1
#define LOW 0
#define INPUT 1
#define OUTPUT 2
#define INPUT_PULLUP 5

#define constrain(amt, low, high) ((amt) < (low) ? (low) : ((amt) > (high) ? (high) : (amt)))

template <class T, class U>
auto min(T a, U b) -> decltype(a < b ? a : b) { return a < b ? a : b; }
template <class T, class U>
auto max(T a, U b) -> decltype(a < b ? b : a) { return a < b ? b : a; }

typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_ESPNOW_FULL 0x300A
#define ESP_ERR_ESPNOW_NOT_FOUND 0x300B
#define ESP_ERR_ESPNOW_ARG 0x3003

typedef int BaseType_t;
typedef uint32_t TickType_t;
typedef void* TaskHandle_t;
#define pdPASS 1
#define pdFAIL 0
#define portMAX_DELAY 0xFFFFFFFFu
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))
inline uint32_t uxTaskGetStackHighWaterMark(TaskHandle_t) { return 0; }

typedef struct { int unused; } portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED {0}
#define portENTER_CRITICAL(m) ((void)(m))
#define portEXIT_CRITICAL(m) ((void)(m))

class HardwareSerial {
public:
    void begin(unsigned long) {}
    void println(const char* text);
    void println() { println(""); }
    void print(const char* text);
    int printf(const char* format, ...) __attribute__((format(printf, 2, 3)));
};
extern HardwareSerial Serial;

inline unsigned long millis() { return host_millis(); }
void delay(uint32_t ms);

void pinMode(int pin, int mode);
int digitalRead(int pin);
void digitalWrite(int pin, int value);
void analogWrite(int pin, int value);
uint32_t analogReadMilliVolts(int pin);

BaseType_t xTaskCreatePinnedToCore(void (*task)(void*), const char* name, uint32_t stackSize,
                                   void* parameter, int priority, TaskHandle_t* handle, int core);
TickType_t xTaskGetTickCount();
void vTaskDelayUntil(TickType_t* previousWake, TickType_t increment);
