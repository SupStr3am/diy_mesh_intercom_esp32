// Host runtime: implements the shims declared in shim/*.h and the stdin/stdout protocol.
//
// Device -> simulator lines:
//   LOG <text>                  serial output
//   PIN <pin> <value>           output pin / PWM change (LEDs)
//   TX <dest12hex> <hex>        ESP-NOW frame (dest FFFFFFFFFFFF = broadcast)
//   AUDIO_OUT <hex>             non-silent mono int16 LE samples written to the "speaker"
// Simulator -> device lines:
//   RX <src12hex> <hex>         ESP-NOW frame delivered by the topology
//   PIN <pin> <0|1>            input pin level (buttons, encoder)
//   ADC <pin> <millivolts>      analog input
//   BEEP                        play one beep now
//   QUIT
#include "Arduino.h"
#include "Wire.h"
#include "WiFi.h"
#include "esp_now.h"
#include "PCMFlowOpus.h"

#include <atomic>
#include <array>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <iostream>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

extern "C" __declspec(dllimport) unsigned int __stdcall timeBeginPeriod(unsigned int);

static constexpr uint32_t HOST_SAMPLE_RATE = 24000;
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
static constexpr int MAX_PINS = 64;

HardwareSerial Serial;
TwoWire Wire;
WiFiClass WiFi;

static std::mutex g_cpu;
static std::mutex g_out;
static std::chrono::steady_clock::time_point g_start = std::chrono::steady_clock::now();

static std::atomic<int> g_pinIn[MAX_PINS];
static std::atomic<uint32_t> g_adc[MAX_PINS];
static std::atomic<bool> g_wifiStarted{false};
static std::atomic<bool> g_decoderInitAllowed{true};
static int g_pinOutLast[MAX_PINS];

static uint8_t g_mac[6] = {0x02, 0, 0, 0, 0, 1};
static host_recv_cb_t g_recvCb = nullptr;
static std::vector<std::array<uint8_t, 6>> g_peers;

static double g_toneHz = 440.0;
static std::atomic<bool> g_beepNow{false};
static std::mt19937 g_rng(1);

struct RxItem {
    uint8_t src[6];
    std::vector<uint8_t> data;
};
static std::mutex g_rxMutex;
static std::condition_variable g_rxCv;
static std::deque<RxItem> g_rxQueue;

// ---------------------------------------------------------------- helpers

static std::string to_hex(const uint8_t* data, size_t len) {
    static const char digits[] = "0123456789ABCDEF";
    std::string out;
    out.resize(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out[i * 2] = digits[data[i] >> 4];
        out[i * 2 + 1] = digits[data[i] & 0x0F];
    }
    return out;
}

static int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static std::vector<uint8_t> from_hex(const std::string& text) {
    std::vector<uint8_t> out;
    for (size_t i = 0; i + 1 < text.size(); i += 2) {
        int hi = hex_value(text[i]);
        int lo = hex_value(text[i + 1]);
        if (hi < 0 || lo < 0) break;
        out.push_back((uint8_t)((hi << 4) | lo));
    }
    return out;
}

void host_send_line(const char* line) {
    std::lock_guard<std::mutex> lock(g_out);
    fputs(line, stdout);
    fputc('\n', stdout);
    fflush(stdout);
}

static void send_log_text(const char* text) {
    std::string current;
    for (const char* p = text;; ++p) {
        if (*p == '\n' || *p == '\r' || *p == '\0') {
            if (!current.empty()) {
                host_send_line(("LOG " + current).c_str());
                current.clear();
            }
            if (*p == '\0') break;
        } else {
            current.push_back(*p);
        }
    }
}

// ---------------------------------------------------------------- scheduler

void host_cpu_acquire() { g_cpu.lock(); }
void host_cpu_release() { g_cpu.unlock(); }

void host_block_ms(uint32_t ms) {
    if (ms < 1) ms = 1;
    g_cpu.unlock();
    host_sleep_us(ms * 1000);
    g_cpu.lock();
}

uint32_t host_millis() {
    return (uint32_t)std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - g_start).count();
}

void delay(uint32_t ms) { host_block_ms(ms); }

BaseType_t xTaskCreatePinnedToCore(void (*task)(void*), const char*, uint32_t, void* parameter,
                                   int, TaskHandle_t* handle, int) {
    std::thread([task, parameter]() {
        host_cpu_acquire();
        task(parameter);
        host_cpu_release();
    }).detach();
    if (handle != nullptr) *handle = (void*)task;
    return pdPASS;
}

TickType_t xTaskGetTickCount() { return host_millis(); }

void vTaskDelayUntil(TickType_t* previousWake, TickType_t increment) {
    TickType_t target = *previousWake + increment;
    TickType_t now = host_millis();
    if (target > now) {
        host_block_ms(target - now);
        *previousWake = target;
    } else {
        host_block_ms(1);
        *previousWake = (now - target > increment * 4) ? now : target;
    }
}

// ---------------------------------------------------------------- serial

void HardwareSerial::println(const char* text) { send_log_text(text); }
void HardwareSerial::print(const char* text) { send_log_text(text); }

int HardwareSerial::printf(const char* format, ...) {
    char buffer[512];
    va_list args;
    va_start(args, format);
    int n = vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    send_log_text(buffer);
    return n;
}

// ---------------------------------------------------------------- pins

int host_pin_read(int pin) {
    return (pin >= 0 && pin < MAX_PINS) ? g_pinIn[pin].load() : 1;
}

void host_set_input_pin(int pin, int value) {
    if (pin >= 0 && pin < MAX_PINS) g_pinIn[pin] = value;
}

void host_pin_write(int pin, int value) {
    if (pin < 0 || pin >= MAX_PINS || g_pinOutLast[pin] == value) return;
    g_pinOutLast[pin] = value;
    char line[48];
    snprintf(line, sizeof(line), "PIN %d %d", pin, value);
    host_send_line(line);
}

uint32_t host_adc_millivolts(int pin) {
    return (pin >= 0 && pin < MAX_PINS) ? g_adc[pin].load() : 0;
}

void host_set_adc_millivolts(int pin, uint32_t millivolts) {
    if (pin >= 0 && pin < MAX_PINS) g_adc[pin] = millivolts;
}

void host_start_wifi() { g_wifiStarted = true; }
bool host_wifi_started() { return g_wifiStarted.load(); }
bool host_decoder_init_allowed() { return g_decoderInitAllowed.load(); }

void pinMode(int, int) {}
int digitalRead(int pin) { return host_pin_read(pin); }
void digitalWrite(int pin, int value) { host_pin_write(pin, value ? 1 : 0); }
void analogWrite(int pin, int value) { host_pin_write(pin, value); }
uint32_t analogReadMilliVolts(int pin) { return host_adc_millivolts(pin); }

// ---------------------------------------------------------------- ESP-NOW

void host_set_recv_cb(host_recv_cb_t cb) { g_recvCb = cb; }

static bool find_peer(const uint8_t* mac, size_t* index) {
    for (size_t i = 0; i < g_peers.size(); ++i) {
        if (memcmp(g_peers[i].data(), mac, 6) == 0) {
            if (index) *index = i;
            return true;
        }
    }
    return false;
}

bool host_peer_registered(const uint8_t* mac) { return find_peer(mac, nullptr); }

bool host_peer_add(const uint8_t* mac) {
    if (find_peer(mac, nullptr)) return true;
    if ((int)g_peers.size() >= ESP_NOW_MAX_PEERS) return false;
    std::array<uint8_t, 6> entry;
    memcpy(entry.data(), mac, 6);
    g_peers.push_back(entry);
    return true;
}

bool host_peer_del(const uint8_t* mac) {
    size_t index;
    if (!find_peer(mac, &index)) return false;
    g_peers.erase(g_peers.begin() + index);
    return true;
}

int host_espnow_send(const uint8_t* mac, const uint8_t* data, size_t len) {
    if (len == 0 || len > ESP_NOW_MAX_DATA_LEN) return ESP_ERR_ESPNOW_ARG;
    if (!find_peer(mac, nullptr)) return ESP_ERR_ESPNOW_NOT_FOUND;
    std::string line = "TX " + to_hex(mac, 6) + " " + to_hex(data, len);
    host_send_line(line.c_str());
    return ESP_OK;
}

esp_err_t esp_now_init() { return ESP_OK; }
esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t cb) {
    static esp_now_recv_cb_t stored;
    stored = cb;
    host_set_recv_cb([](const uint8_t* src, const uint8_t* data, int len) {
        uint8_t srcCopy[6];
        memcpy(srcCopy, src, 6);
        esp_now_recv_info_t info = {srcCopy, g_mac, nullptr};
        stored(&info, data, len);
    });
    return ESP_OK;
}
esp_err_t esp_now_add_peer(const esp_now_peer_info_t* peer) {
    return host_peer_add(peer->peer_addr) ? ESP_OK : ESP_ERR_ESPNOW_FULL;
}
esp_err_t esp_now_del_peer(const uint8_t* mac) {
    return host_peer_del(mac) ? ESP_OK : ESP_ERR_ESPNOW_NOT_FOUND;
}
esp_err_t esp_now_send(const uint8_t* mac, const uint8_t* data, size_t len) {
    return host_espnow_send(mac, data, len);
}

// ---------------------------------------------------------------- audio

void host_set_mac(const uint8_t* mac) { memcpy(g_mac, mac, 6); }
void host_get_mac(uint8_t* mac) { memcpy(mac, g_mac, 6); }
void host_set_tone_hz(double hz) { g_toneHz = hz; }

// One smooth beep: sine with raised-cosine fade in/out, so there are no clicks.
int host_i2s_read(void* dest, size_t size, size_t* bytesRead) {
    static uint32_t deadline = 0;
    static uint64_t sampleIndex = 0;
    static uint64_t beepStart = 0;
    static bool scheduled = false;

    const size_t frames = size / (2 * sizeof(int16_t));
    const uint32_t frameMs = (uint32_t)((frames * 1000) / HOST_SAMPLE_RATE);
    const uint32_t now = host_millis();

    if (deadline == 0) deadline = now;
    deadline += frameMs;
    if (deadline > now) {
        host_block_ms(deadline - now);
    } else {
        host_block_ms(1);
        if (now - deadline > 200) deadline = now;
    }

    const double fade = 0.012 * HOST_SAMPLE_RATE;
    const uint64_t beepLength = (uint64_t)(0.30 * HOST_SAMPLE_RATE);
    const double amplitude = 8000.0;

    if (!scheduled) {
        beepStart = sampleIndex + (uint64_t)((1.5 + (g_rng() % 2000) / 1000.0) * HOST_SAMPLE_RATE);
        scheduled = true;
    }
    if (g_beepNow.exchange(false)) {
        beepStart = sampleIndex;
    }

    int16_t* out = (int16_t*)dest;
    for (size_t i = 0; i < frames; ++i, ++sampleIndex) {
        double value = 0.0;
        if (sampleIndex >= beepStart && sampleIndex < beepStart + beepLength) {
            const double t = (double)(sampleIndex - beepStart);
            double envelope = 1.0;
            const double fromEnd = (double)(beepLength - (sampleIndex - beepStart));
            if (t < fade) envelope = 0.5 - 0.5 * cos(M_PI * t / fade);
            else if (fromEnd < fade) envelope = 0.5 - 0.5 * cos(M_PI * fromEnd / fade);
            value = amplitude * envelope * sin(2.0 * M_PI * g_toneHz * t / HOST_SAMPLE_RATE);
        } else if (sampleIndex >= beepStart + beepLength) {
            beepStart = sampleIndex + (uint64_t)((3.0 + (g_rng() % 4000) / 1000.0) * HOST_SAMPLE_RATE);
        }
        out[i * 2] = (int16_t)value;
        out[i * 2 + 1] = (int16_t)value;
    }

    *bytesRead = frames * 2 * sizeof(int16_t);
    return ESP_OK;
}

int host_i2s_write(const void* src, size_t size, size_t* bytesWritten) {
    const int16_t* in = (const int16_t*)src;
    const size_t frames = size / (2 * sizeof(int16_t));
    std::vector<uint8_t> mono(frames * 2);
    int peak = 0;
    for (size_t i = 0; i < frames; ++i) {
        const int16_t sample = in[i * 2];
        mono[i * 2] = (uint8_t)(sample & 0xFF);
        mono[i * 2 + 1] = (uint8_t)((sample >> 8) & 0xFF);
        peak = std::max(peak, abs((int)sample));
    }
    if (peak >= 100) {
        std::string line = "AUDIO_OUT " + to_hex(mono.data(), mono.size());
        host_send_line(line.c_str());
    }
    *bytesWritten = size;
    host_block_ms(1);
    return ESP_OK;
}

// ---------------------------------------------------------------- codec stand-in

static uint8_t mulaw_encode(int sample) {
    const int BIAS = 0x84, CLIP = 32635;
    int sign = (sample >> 8) & 0x80;
    if (sign) sample = -sample;
    if (sample > CLIP) sample = CLIP;
    sample += BIAS;
    int exponent = 7;
    for (int mask = 0x4000; (sample & mask) == 0 && exponent > 0; --exponent, mask >>= 1) {}
    int mantissa = (sample >> (exponent + 3)) & 0x0F;
    return (uint8_t)~(sign | (exponent << 4) | mantissa);
}

static int mulaw_decode(uint8_t code) {
    const int BIAS = 0x84;
    code = (uint8_t)~code;
    int sign = code & 0x80;
    int exponent = (code >> 4) & 0x07;
    int mantissa = code & 0x0F;
    int sample = (((mantissa << 3) + BIAS) << exponent) - BIAS;
    return sign ? -sample : sample;
}

static constexpr size_t DECIMATION = 8;

size_t OpusEncoder::encodeFrame(const int16_t* pcm, size_t frames, uint8_t* out, size_t capacity) {
    const size_t count = frames / DECIMATION;
    if (count == 0 || count > capacity) return 0;
    for (size_t i = 0; i < count; ++i) {
        int sum = 0;
        for (size_t k = 0; k < DECIMATION; ++k) sum += pcm[i * DECIMATION + k];
        out[i] = mulaw_encode(sum / (int)DECIMATION);
    }
    return count;
}

size_t OpusDecoder::decodePacket(const uint8_t* packet, size_t packetBytes, int16_t* pcm, size_t maxFrames) {
    if (packet == nullptr || packetBytes == 0) {
        // Concealment: fade the last sample out.
        for (size_t i = 0; i < maxFrames; ++i) {
            pcm[i] = (int16_t)(lastSample * (double)(maxFrames - 1 - i) / (double)maxFrames);
        }
        lastSample = 0;
        return maxFrames;
    }

    const size_t frames = packetBytes * DECIMATION;
    if (frames > maxFrames) return 0;

    int previous = lastSample;
    for (size_t i = 0; i < packetBytes; ++i) {
        const int current = mulaw_decode(packet[i]);
        for (size_t k = 0; k < DECIMATION; ++k) {
            pcm[i * DECIMATION + k] = (int16_t)(previous + (current - previous) * (int)(k + 1) / (int)DECIMATION);
        }
        previous = current;
    }
    lastSample = (int16_t)previous;
    return frames;
}

// ---------------------------------------------------------------- stdin / delivery threads

static void reader_thread() {
    std::string line;
    while (std::getline(std::cin, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        std::istringstream in(line);
        std::string cmd;
        in >> cmd;
        if (cmd == "RX") {
            std::string src, payload;
            in >> src >> payload;
            std::vector<uint8_t> mac = from_hex(src);
            if (mac.size() != 6) continue;
            RxItem item;
            memcpy(item.src, mac.data(), 6);
            item.data = from_hex(payload);
            {
                std::lock_guard<std::mutex> lock(g_rxMutex);
                if (g_rxQueue.size() < 512) g_rxQueue.push_back(std::move(item));
            }
            g_rxCv.notify_one();
        } else if (cmd == "PIN") {
            int pin, value;
            if (in >> pin >> value && pin >= 0 && pin < MAX_PINS) g_pinIn[pin] = value;
        } else if (cmd == "ADC") {
            int pin;
            uint32_t mv;
            if (in >> pin >> mv && pin >= 0 && pin < MAX_PINS) g_adc[pin] = mv;
        } else if (cmd == "BEEP") {
            g_beepNow = true;
        } else if (cmd == "DECODER_FAIL") {
            int fail;
            if (in >> fail) g_decoderInitAllowed = !fail;
        } else if (cmd == "QUIT") {
            break;
        }
    }
    fflush(stdout);
    _Exit(0);
}

static void delivery_thread() {
    while (true) {
        RxItem item;
        {
            std::unique_lock<std::mutex> lock(g_rxMutex);
            g_rxCv.wait(lock, [] { return !g_rxQueue.empty(); });
            item = std::move(g_rxQueue.front());
            g_rxQueue.pop_front();
        }
        host_cpu_acquire();
        if (g_recvCb != nullptr) {
            g_recvCb(item.src, item.data.data(), (int)item.data.size());
        }
        host_cpu_release();
        std::this_thread::yield();
    }
}

void host_start(uint32_t seed) {
    timeBeginPeriod(1);
    g_rng.seed(seed);
    for (int i = 0; i < MAX_PINS; ++i) {
        g_pinIn[i] = 1;
        g_adc[i] = 1050;
        g_pinOutLast[i] = -1;
    }
    std::thread(reader_thread).detach();
    std::thread(delivery_thread).detach();
}
