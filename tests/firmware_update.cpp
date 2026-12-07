#include <algorithm>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#define HARDWARECONTROLS_H

class String {
    std::string value;
public:
    String() = default;
    String(const char* s) : value(s) {}
    String(const std::string& s) : value(s) {}
    size_t length() const { return value.size(); }
    bool startsWith(const char* prefix) const { return value.compare(0, std::strlen(prefix), prefix) == 0; }
    String substring(size_t start) const { return value.substr(start); }
    const char* c_str() const { return value.c_str(); }
    bool operator==(const char* s) const { return value == s; }
    String operator+(const String& other) const { return value + other.value; }
};

struct SerialMock {
    std::string lastLine;
    std::vector<std::string> lines;
    void println(const char* line) { lastLine = line; lines.push_back(line); }
    void printf(const char* format, ...) {
        char buffer[512];
        va_list args;
        va_start(args, format);
        std::vsnprintf(buffer, sizeof(buffer), format, args);
        va_end(args);
        lastLine = buffer;
        lines.push_back(buffer);
    }
} Serial;

unsigned long nowMs = 0;
unsigned long clockReadyAt = 0;
unsigned long millis() { return nowMs; }
void delay(unsigned long ms) { nowMs += ms; }
void configTime(long, int, const char*, const char*) {}
time_t mockTime(time_t* result) {
    const time_t value = nowMs >= clockReadyAt ? 1609459200 : 0;
    if (result != nullptr) *result = value;
    return value;
}

struct ESPMock {
    bool restarted = false;
    void restart() { restarted = true; }
} ESP;

class HardwareControls {
public:
    int battery = 100;
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<uint8_t> ledHistory;
    int restores = 0;
    int getCachedBatteryPercentage() const { return battery; }
    void showUpdateLed(uint8_t index) {
        std::lock_guard<std::mutex> lock(mutex);
        ledHistory.push_back(index);
        changed.notify_all();
    }
    void restoreLeds() {
        std::lock_guard<std::mutex> lock(mutex);
        ++restores;
    }
};

void waitForLedSteps(HardwareControls& controls, size_t count) {
    std::unique_lock<std::mutex> lock(controls.mutex);
    const size_t target = controls.ledHistory.size() + count;
    assert(controls.changed.wait_for(lock, std::chrono::seconds(2),
                                    [&] { return controls.ledHistory.size() >= target; }));
}
HardwareControls* observeBlockingWork = nullptr;
int observedBlockingCalls = 0;

struct MockSemaphore {
    std::mutex mutex;
    std::condition_variable changed;
    bool signaled = false;
};
struct MockTask {
    std::mutex mutex;
    std::condition_variable changed;
    bool notified = false;
    std::thread thread;
};
using SemaphoreHandle_t = MockSemaphore*;
using TaskHandle_t = MockTask*;
constexpr int pdTRUE = 1;
constexpr int pdPASS = 1;
constexpr int portMAX_DELAY = -1;
int pdMS_TO_TICKS(int ms) { return ms; }
bool failSemaphore = false;
bool failTask = false;
TaskHandle_t activeTask = nullptr;
thread_local TaskHandle_t currentTask = nullptr;

SemaphoreHandle_t xSemaphoreCreateBinary() {
    return failSemaphore ? nullptr : new MockSemaphore;
}
void vSemaphoreDelete(SemaphoreHandle_t semaphore) { delete semaphore; }
void xSemaphoreGive(SemaphoreHandle_t semaphore) {
    std::lock_guard<std::mutex> lock(semaphore->mutex);
    semaphore->signaled = true;
    semaphore->changed.notify_one();
}
void xSemaphoreTake(SemaphoreHandle_t semaphore, int) {
    {
        std::unique_lock<std::mutex> lock(semaphore->mutex);
        semaphore->changed.wait(lock, [semaphore] { return semaphore->signaled; });
    }
    activeTask->thread.join();
    delete activeTask;
    activeTask = nullptr;
}
int xTaskCreate(void (*function)(void*), const char*, int, void* parameter, int, TaskHandle_t* task) {
    if (failTask) return 0;
    *task = activeTask = new MockTask;
    activeTask->thread = std::thread([function, parameter] {
        currentTask = activeTask;
        function(parameter);
    });
    return pdPASS;
}
void xTaskNotifyGive(TaskHandle_t task) {
    std::lock_guard<std::mutex> lock(task->mutex);
    task->notified = true;
    task->changed.notify_one();
}
int ulTaskNotifyTake(int, int) {
    std::unique_lock<std::mutex> lock(currentTask->mutex);
    return currentTask->changed.wait_for(lock, std::chrono::milliseconds(1),
                                         [] { return currentTask->notified; }) ? 1 : 0;
}
void vTaskDelete(TaskHandle_t) {}

constexpr int WIFI_STA = 1;
constexpr int WIFI_OFF = 0;
constexpr int WL_CONNECTED = 3;
struct WiFiMock {
    bool found = true;
    bool connects = true;
    bool scanned = false;
    bool disconnected = false;
    bool autoReconnect = true;
    bool modeWorks = true;
    HardwareControls* waitForAnimation = nullptr;
    void persistent(bool) {
        assert(!Serial.lines.empty() && Serial.lines.front().find("OTA: current firmware version: ") == 0);
    }
    bool mode(int) { return modeWorks; }
    int scanNetworks(bool, bool, bool, int) {
        scanned = true;
        if (waitForAnimation) waitForLedSteps(*waitForAnimation, 4);
        return found ? 1 : 0;
    }
    String SSID(int) { return "ICUpdate"; }
    void scanDelete() {}
    bool setAutoReconnect(bool value) { autoReconnect = value; return true; }
    void begin(const char*, const char*) {}
    int status() const { return connects ? WL_CONNECTED : 0; }
    bool disconnect(bool, bool, unsigned long) { disconnected = true; return true; }
} WiFi;

using wifi_second_chan_t = int;
using esp_err_t = int;
constexpr int ESP_OK = 0;
int channelRestores = 0;
int esp_wifi_get_channel(uint8_t* channel, wifi_second_chan_t* secondary) {
    *channel = 1; *secondary = 0; return ESP_OK;
}
int esp_wifi_set_channel(uint8_t channel, wifi_second_chan_t) {
    assert(channel == 1); ++channelRestores; return ESP_OK;
}

struct esp_partition_t { size_t size; };
esp_partition_t targetPartition{1966080};
const esp_partition_t* esp_ota_get_next_update_partition(const esp_partition_t*) { return &targetPartition; }

struct UpdateMock {
    bool started = false;
    bool aborted = false;
    bool ended = false;
    bool failWrite = false;
    size_t written = 0;
    bool begin(size_t) { started = true; return true; }
    size_t write(uint8_t*, size_t size) {
        if (observeBlockingWork) {
            waitForLedSteps(*observeBlockingWork, 2);
            ++observedBlockingCalls;
        }
        if (failWrite) return 0;
        written += size;
        return size;
    }
    bool end() { ended = true; return true; }
    void abort() { aborted = true; }
    const char* errorString() const { return "test error"; }
} Update;

struct Response {
    int status;
    const char* location;
    int size;
    std::string body;
    bool connected;

    Response(int code = 0, const char* redirect = "", int length = 0,
             const std::string& bytes = "", bool isConnected = true)
        : status(code), location(redirect), size(length), body(bytes), connected(isConnected) {}
};
std::vector<Response> responses;
size_t responseIndex = 0;
std::vector<std::string> urls;

class NetworkClient {
public:
    std::string body;
    size_t offset = 0;
    bool isConnected = true;
    int available() { return static_cast<int>(body.size() - offset); }
    bool connected() { return isConnected; }
    int read(uint8_t* buffer, size_t count) {
        count = std::min(count, body.size() - offset);
        std::memcpy(buffer, body.data() + offset, count);
        offset += count;
        return static_cast<int>(count);
    }
};

class NetworkClientSecure : public NetworkClient {
public:
    void useBuiltinCACertBundle() {}
    void setHandshakeTimeout(unsigned long) {}
};

constexpr int HTTP_CODE_FOUND = 302;
constexpr int HTTP_CODE_OK = 200;
class HTTPClient {
    NetworkClientSecure* client = nullptr;
    Response response{};
    bool reuse = true;
public:
    void setReuse(bool value) { reuse = value; }
    void setConnectTimeout(int) {}
    void setTimeout(int) {}
    bool begin(NetworkClientSecure& c, const String& url) {
        assert(!reuse);
        client = &c;
        urls.emplace_back(url.c_str());
        return true;
    }
    int GET() {
        if (observeBlockingWork) {
            waitForLedSteps(*observeBlockingWork, 2);
            ++observedBlockingCalls;
        }
        assert(responseIndex < responses.size());
        response = responses[responseIndex++];
        client->body = response.body;
        client->offset = 0;
        client->isConnected = response.connected;
        return response.status;
    }
    String getLocation() const { return response.location; }
    int getSize() const { return response.size; }
    NetworkClient& getStream() { return *client; }
    void end() {}
};

#define time mockTime
#include "../FirmwareUpdater.cpp"
#undef time

void reset() {
    assert(activeTask == nullptr);
    Serial.lines.clear();
    Serial.lastLine.clear();
    failSemaphore = false;
    failTask = false;
    observeBlockingWork = nullptr;
    observedBlockingCalls = 0;
    nowMs = 0;
    clockReadyAt = 0;
    channelRestores = 0;
    responseIndex = 0;
    responses.clear();
    urls.clear();
    WiFi = WiFiMock{};
    Update = UpdateMock{};
    ESP = ESPMock{};
}

int main() {
    HardwareControls controls;
    const std::string versionLog = std::string("OTA: current firmware version: ") +
        (CURRENT_FIRMWARE_VERSION[0] != '\0' ? CURRENT_FIRMWARE_VERSION : "(unversioned)") + "\n";
    FirmwareUpdater::checkAtStartup(controls, false);
    assert(Serial.lines.size() == 2 && Serial.lines[0] == versionLog);
    assert(Serial.lastLine == "OTA: local provisioning failed; update check skipped");
    assert(!WiFi.scanned);
    reset();
#ifdef TEST_INVALID_VERSION
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(Serial.lines[0] == versionLog);
    assert(!WiFi.scanned);
    assert(Serial.lastLine == "OTA: invalid firmware version; update check skipped");
    return 0;
#endif
    controls.battery = 49;
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(Serial.lines[0] == versionLog);
    assert(!WiFi.scanned);
    assert(controls.ledHistory.empty() && controls.restores == 0);

    reset();
    controls.battery = 50;
    WiFi.found = false;
    WiFi.waitForAnimation = &controls;
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(Serial.lines[0] == versionLog);
    assert(WiFi.scanned && channelRestores == 1 && urls.empty());
    assert(controls.ledHistory.size() >= 5);
    assert((std::vector<uint8_t>(controls.ledHistory.begin(), controls.ledHistory.begin() + 5) ==
            std::vector<uint8_t>{0, 1, 2, 1, 0}));
    assert(controls.restores == 1);

    reset();
    failSemaphore = true;
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(!WiFi.scanned && controls.restores == 1);
    assert(Serial.lastLine == "OTA: unable to create update indicator; update check skipped");

    reset();
    failTask = true;
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(!WiFi.scanned && controls.restores == 2);
    assert(Serial.lastLine == "OTA: unable to start update indicator; update check skipped");

    reset();
    WiFi.modeWorks = false;
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(!WiFi.scanned && controls.restores == 3);

    reset();
    WiFi.connects = false;
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(nowMs == 10000 && WiFi.disconnected && channelRestores == 1 && urls.empty());

    reset();
    clockReadyAt = 22000;
    const std::string currentRelease =
        std::string("https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/") +
        CURRENT_FIRMWARE_VERSION;
    responses = {{302, currentRelease.c_str(), 0, ""}};
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(nowMs == 22000 && responseIndex == 1 && WiFi.disconnected && channelRestores == 1);

    reset();
    clockReadyAt = ~0UL;
    const int restoresBeforeTimeout = controls.restores;
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(nowMs == 30000 && urls.empty() && WiFi.disconnected && channelRestores == 1);
    assert(controls.restores == restoresBeforeTimeout + 1);
    assert(Serial.lastLine == "OTA: clock synchronization timed out; check Internet, DNS and UDP port 123");

#if !defined(FIRMWARE_VERSION) && defined(LOCAL_FIRMWARE_VERSION)
    assert(std::strcmp(CURRENT_FIRMWARE_VERSION, LOCAL_FIRMWARE_VERSION) == 0);
    FirmwareVersion version;
    assert(parseFirmwareVersion(CURRENT_FIRMWARE_VERSION, version));
    const std::string sameRelease =
        std::string("https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/") +
        CURRENT_FIRMWARE_VERSION;
    reset();
    responses = {{302, sameRelease.c_str(), 0, ""}};
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(responseIndex == 1 && !Update.started && !ESP.restarted);

    const std::string newerRelease =
        "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/release-v1" +
        std::string(version.lengths[0], '0') + ".0.0";
    reset();
    responses = {{302, newerRelease.c_str(), 0, ""}, {302, "https://example.com/image.bin", 0, ""}};
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(responseIndex == 2 && !Update.started && !ESP.restarted);
    return 0;
#elif defined(FIRMWARE_VERSION)
    assert(std::strcmp(CURRENT_FIRMWARE_VERSION, FIRMWARE_VERSION) == 0);
#endif

    reset();
    responses = {{302, "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/release-v1.2.3", 0, ""}};
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(responseIndex == 1 && !Update.started && !ESP.restarted);

    reset();
    responses = {{302, "https://example.com/releases/tag/release-v2.0.0", 0, ""}};
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(!Update.started && !ESP.restarted);

    reset();
    responses = {
        {302, "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/release-v1.2.4", 0, ""},
        {302, "https://example.com/image.bin", 0, ""}
    };
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(responseIndex == 2 && !Update.started && !ESP.restarted);

    reset();
    responses = {
        {302, "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/release-v1.2.4", 0, ""},
        {302, "https://release-assets.githubusercontent.com/path", 0, ""},
        {200, "", 4, "test"}
    };
    observeBlockingWork = &controls;
    const int restoresBeforeUpdate = controls.restores;
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(responseIndex == 3 && Update.started && Update.ended && Update.written == 4 && ESP.restarted);
    assert(observedBlockingCalls == 4 && controls.restores == restoresBeforeUpdate + 1);
    assert(urls[1] == "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/download/release-v1.2.4/intercom-esp32.bin");

    reset();
    responses = {
        {302, "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/release-v1.2.4", 0, ""},
        {302, "https://release-assets.githubusercontent.com/path", 0, ""},
        {200, "", 10, "test", false}
    };
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(Update.started && Update.aborted && !Update.ended && !ESP.restarted);

    reset();
    responses = {
        {302, "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/release-v1.2.4", 0, ""},
        {302, "https://release-assets.githubusercontent.com/path", 0, ""},
        {200, "", 10, ""}
    };
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(nowMs == 10000 && Update.aborted && !Update.ended && !ESP.restarted);

    reset();
    responses = {
        {302, "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/release-v1.2.4", 0, ""},
        {302, "https://release-assets.githubusercontent.com/path", 0, ""},
        {200, "", 1966081, "test"}
    };
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(!Update.started && !ESP.restarted);

    reset();
    Update.failWrite = true;
    responses = {
        {302, "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/release-v1.2.4", 0, ""},
        {302, "https://release-assets.githubusercontent.com/path", 0, ""},
        {200, "", 4, "test"}
    };
    FirmwareUpdater::checkAtStartup(controls, true);
    assert(Update.started && Update.aborted && !Update.ended && !ESP.restarted);
}
