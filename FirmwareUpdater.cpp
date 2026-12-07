#include "FirmwareUpdater.h"
#include "Config.h"
#include "FirmwareVersion.h"
#include "HardwareControls.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Update.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <time.h>

namespace {
#ifdef FIRMWARE_VERSION
constexpr const char* CURRENT_FIRMWARE_VERSION = FIRMWARE_VERSION;
#elif defined(LOCAL_FIRMWARE_VERSION)
constexpr const char* CURRENT_FIRMWARE_VERSION = LOCAL_FIRMWARE_VERSION;
#else
constexpr const char* CURRENT_FIRMWARE_VERSION = "";
#endif
constexpr char UPDATE_SSID[] = "ICUpdate";
constexpr char UPDATE_PASSWORD[] = "icupdate";
constexpr char RELEASE_URL[] = "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/latest";
constexpr char RELEASE_TAG_PREFIX[] = "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/";
constexpr char RELEASE_DOWNLOAD_PREFIX[] = "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/download/";
constexpr char ASSET_HOST_PREFIX[] = "https://release-assets.githubusercontent.com/";
constexpr int MIN_UPDATE_BATTERY = 50;
constexpr unsigned long CONNECT_TIMEOUT_MS = 10000;
// Allow the ESP32 SNTP client's 15-second first-server timeout and fallback.
constexpr unsigned long TIME_SYNC_TIMEOUT_MS = 30000;
constexpr unsigned long DOWNLOAD_TIMEOUT_MS = 300000;
constexpr uint16_t HTTP_TIMEOUT_MS = 10000;

class UpdateIndicator {
    HardwareControls& controls;
    SemaphoreHandle_t stopped = nullptr;
    TaskHandle_t task = nullptr;

    static void animate(void* parameter) {
        UpdateIndicator& indicator = *static_cast<UpdateIndicator*>(parameter);
        uint8_t step = 0;
        while (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(200)) == 0) {
            step = (step + 1) % 4;
            indicator.controls.showUpdateLed(step == 3 ? 1 : step);
        }
        xSemaphoreGive(indicator.stopped);
        vTaskDelete(nullptr);
    }

public:
    explicit UpdateIndicator(HardwareControls& hardwareControls) : controls(hardwareControls) {}

    bool start() {
        stopped = xSemaphoreCreateBinary();
        if (stopped == nullptr) {
            Serial.println("OTA: unable to create update indicator; update check skipped");
            return false;
        }
        controls.showUpdateLed(0);
        if (xTaskCreate(animate, "otaLeds", 2048, this, 1, &task) != pdPASS) {
            controls.restoreLeds();
            Serial.println("OTA: unable to start update indicator; update check skipped");
            return false;
        }
        return true;
    }

    ~UpdateIndicator() {
        if (task != nullptr) {
            xTaskNotifyGive(task);
            xSemaphoreTake(stopped, portMAX_DELAY);
            controls.restoreLeds();
        }
        if (stopped != nullptr) vSemaphoreDelete(stopped);
    }
};

bool waitForConnection() {
    WiFi.begin(UPDATE_SSID, UPDATE_PASSWORD);
    const unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < CONNECT_TIMEOUT_MS) {
        delay(100);
    }
    if (WiFi.status() == WL_CONNECTED) return true;
    Serial.println("OTA: Wi-Fi connection timed out");
    return false;
}

bool syncClock() {
    configTime(0, 0, "pool.ntp.org", "time.google.com");
    const unsigned long start = millis();
    while (time(nullptr) < 1609459200 && millis() - start < TIME_SYNC_TIMEOUT_MS) {
        delay(100);
    }
    if (time(nullptr) >= 1609459200) return true;
    Serial.println("OTA: clock synchronization timed out; check Internet, DNS and UDP port 123");
    return false;
}

bool getRedirect(NetworkClientSecure& client, const String& url, String& location) {
    HTTPClient http;
    http.setReuse(false);
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);
    if (!http.begin(client, url)) {
        Serial.println("OTA: HTTPS request initialization failed");
        return false;
    }
    const int status = http.GET();
    if (status != HTTP_CODE_FOUND) {
        Serial.printf("OTA: expected redirect, got HTTP status %d\n", status);
        http.end();
        return false;
    }
    location = http.getLocation();
    http.end();
    if (location.length() == 0) {
        Serial.println("OTA: redirect location missing");
        return false;
    }
    return true;
}

bool installImage(NetworkClientSecure& client, const String& url) {
    HTTPClient http;
    http.setReuse(false);
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);
    if (!http.begin(client, url)) {
        Serial.println("OTA: image request initialization failed");
        return false;
    }
    const int status = http.GET();
    if (status != HTTP_CODE_OK) {
        Serial.printf("OTA: image request failed, HTTP status %d\n", status);
        http.end();
        return false;
    }
    const int size = http.getSize();
    const esp_partition_t* target = esp_ota_get_next_update_partition(nullptr);
    if (size <= 0 || target == nullptr || static_cast<size_t>(size) > target->size) {
        Serial.println("OTA: invalid image size or no suitable update partition");
        http.end();
        return false;
    }
    if (!Update.begin(static_cast<size_t>(size))) {
        Serial.printf("OTA: cannot start update: %s\n", Update.errorString());
        http.end();
        return false;
    }
    NetworkClient& stream = http.getStream();
    uint8_t buffer[1024];
    size_t written = 0;
    const unsigned long start = millis();
    unsigned long lastData = start;
    while (written < static_cast<size_t>(size)) {
        const unsigned long now = millis();
        if (now - start >= DOWNLOAD_TIMEOUT_MS || now - lastData >= HTTP_TIMEOUT_MS) {
            Serial.printf("OTA: image download timed out after %u of %d bytes\n",
                          static_cast<unsigned>(written), size);
            Update.abort();
            http.end();
            return false;
        }
        const int available = stream.available();
        if (available <= 0) {
            if (!stream.connected()) {
                Serial.println("OTA: image connection closed before download completed");
                Update.abort();
                http.end();
                return false;
            }
            delay(10);
            continue;
        }
        size_t count = static_cast<size_t>(available);
        if (count > sizeof(buffer)) count = sizeof(buffer);
        if (count > static_cast<size_t>(size) - written) count = static_cast<size_t>(size) - written;
        const int received = stream.read(buffer, count);
        if (received <= 0) continue;
        if (Update.write(buffer, static_cast<size_t>(received)) != static_cast<size_t>(received)) {
            Serial.printf("OTA: image write failed: %s\n", Update.errorString());
            Update.abort();
            http.end();
            return false;
        }
        written += static_cast<size_t>(received);
        lastData = millis();
    }
    if (!Update.end()) {
        Serial.printf("OTA: image verification failed: %s\n", Update.errorString());
        http.end();
        return false;
    }
    http.end();
    return true;
}

void checkRelease() {
    NetworkClientSecure client;
    client.useBuiltinCACertBundle();
    client.setHandshakeTimeout(10);
    String location;
    if (!getRedirect(client, RELEASE_URL, location)) return;
    if (!location.startsWith(RELEASE_TAG_PREFIX)) {
        Serial.println("OTA: unexpected release redirect");
        return;
    }
    const String tag = location.substring(sizeof(RELEASE_TAG_PREFIX) - 1);
    FirmwareVersion current;
    FirmwareVersion latest;
    if (!parseFirmwareVersion(CURRENT_FIRMWARE_VERSION, current) ||
        !parseFirmwareVersion(tag.c_str(), latest)) {
        Serial.println("OTA: invalid firmware or release version");
        return;
    }
    if (compareFirmwareVersions(latest, current) <= 0) {
        Serial.println("OTA: firmware is up to date");
        return;
    }

    Serial.printf("OTA: installing %s\n", tag.c_str());
    const String downloadUrl = String(RELEASE_DOWNLOAD_PREFIX) + tag + "/intercom-esp32.bin";
    if (!getRedirect(client, downloadUrl, location)) return;
    if (!location.startsWith(ASSET_HOST_PREFIX)) {
        Serial.println("OTA: unexpected image redirect");
        return;
    }
    if (installImage(client, location)) {
        Serial.println("OTA: update installed; restarting");
        ESP.restart();
    }
}
}

void FirmwareUpdater::checkAtStartup(HardwareControls& controls, bool provisioningSucceeded) {
    Serial.printf("OTA: current firmware version: %s\n",
                  CURRENT_FIRMWARE_VERSION[0] != '\0' ? CURRENT_FIRMWARE_VERSION : "(unversioned)");
    if (!provisioningSucceeded) {
        Serial.println("OTA: local provisioning failed; update check skipped");
        return;
    }
    FirmwareVersion current;
    if (!parseFirmwareVersion(CURRENT_FIRMWARE_VERSION, current)) {
        Serial.println("OTA: invalid firmware version; update check skipped");
        return;
    }
    if (controls.getCachedBatteryPercentage() < MIN_UPDATE_BATTERY) {
        Serial.println("OTA: battery below 50% or unavailable; update check skipped");
        return;
    }
    UpdateIndicator indicator(controls);
    if (!indicator.start()) return;
    WiFi.persistent(false);
    if (!WiFi.mode(WIFI_STA)) {
        Serial.println("OTA: failed to start Wi-Fi");
        return;
    }
    uint8_t originalChannel;
    wifi_second_chan_t originalSecondary;
    if (esp_wifi_get_channel(&originalChannel, &originalSecondary) != ESP_OK) {
        Serial.println("OTA: unable to determine mesh Wi-Fi channel");
        return;
    }

    const int count = WiFi.scanNetworks(false, false, false, 120);
    bool found = false;
    if (count < 0) {
        Serial.printf("OTA: Wi-Fi scan failed (%d)\n", count);
    } else {
        for (int i = 0; i < count; ++i) {
            if (WiFi.SSID(i) == UPDATE_SSID) {
                found = true;
                break;
            }
        }
    }
    WiFi.scanDelete();
    if (found) {
        WiFi.setAutoReconnect(false);
        if (waitForConnection() && syncClock()) checkRelease();
        if (!WiFi.disconnect(false, false, 2000)) {
            Serial.println("OTA: failed to disconnect update Wi-Fi; restarting radio");
            if (!WiFi.mode(WIFI_OFF) || !WiFi.mode(WIFI_STA)) {
                Serial.println("OTA: failed to restart Wi-Fi");
            }
        }
    }
    const esp_err_t result = esp_wifi_set_channel(originalChannel, originalSecondary);
    if (result != ESP_OK) Serial.printf("OTA: failed to restore mesh channel: %d\n", static_cast<int>(result));
}
