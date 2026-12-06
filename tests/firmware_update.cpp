#include <algorithm>
#include <cassert>
#include <cstdarg>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#define HARDWARECONTROLS_H
#define FIRMWARE_VERSION "release-v1.2.3"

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
    void println(const char*) {}
    void printf(const char*, ...) {}
} Serial;

unsigned long nowMs = 0;
unsigned long millis() { return nowMs; }
void delay(unsigned long ms) { nowMs += ms; }
void configTime(long, int, const char*, const char*) {}

struct ESPMock {
    bool restarted = false;
    void restart() { restarted = true; }
} ESP;

class HardwareControls {
public:
    int battery = 100;
    int getCachedBatteryPercentage() const { return battery; }
};

constexpr int WIFI_STA = 1;
constexpr int WIFI_OFF = 0;
constexpr int WL_CONNECTED = 3;
struct WiFiMock {
    bool found = true;
    bool connects = true;
    bool scanned = false;
    bool disconnected = false;
    bool autoReconnect = true;
    void persistent(bool) {}
    bool mode(int) { return true; }
    int scanNetworks(bool, bool, bool, int) { scanned = true; return found ? 1 : 0; }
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
    size_t write(uint8_t*, size_t size) { if (failWrite) return 0; written += size; return size; }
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

#include "../FirmwareUpdater.cpp"

void reset() {
    nowMs = 0;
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
    controls.battery = 49;
    FirmwareUpdater::checkAtStartup(controls);
    assert(!WiFi.scanned);

    reset();
    controls.battery = 50;
    WiFi.found = false;
    FirmwareUpdater::checkAtStartup(controls);
    assert(WiFi.scanned && channelRestores == 1 && urls.empty());

    reset();
    WiFi.connects = false;
    FirmwareUpdater::checkAtStartup(controls);
    assert(nowMs == 10000 && WiFi.disconnected && channelRestores == 1 && urls.empty());

    reset();
    responses = {{302, "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/release-v1.2.3", 0, ""}};
    FirmwareUpdater::checkAtStartup(controls);
    assert(responseIndex == 1 && !Update.started && !ESP.restarted);

    reset();
    responses = {{302, "https://example.com/releases/tag/release-v2.0.0", 0, ""}};
    FirmwareUpdater::checkAtStartup(controls);
    assert(!Update.started && !ESP.restarted);

    reset();
    responses = {
        {302, "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/release-v1.2.4", 0, ""},
        {302, "https://example.com/image.bin", 0, ""}
    };
    FirmwareUpdater::checkAtStartup(controls);
    assert(responseIndex == 2 && !Update.started && !ESP.restarted);

    reset();
    responses = {
        {302, "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/release-v1.2.4", 0, ""},
        {302, "https://release-assets.githubusercontent.com/path", 0, ""},
        {200, "", 4, "test"}
    };
    FirmwareUpdater::checkAtStartup(controls);
    assert(responseIndex == 3 && Update.started && Update.ended && Update.written == 4 && ESP.restarted);
    assert(urls[1] == "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/download/release-v1.2.4/intercom-esp32.bin");

    reset();
    responses = {
        {302, "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/release-v1.2.4", 0, ""},
        {302, "https://release-assets.githubusercontent.com/path", 0, ""},
        {200, "", 10, "test", false}
    };
    FirmwareUpdater::checkAtStartup(controls);
    assert(Update.started && Update.aborted && !Update.ended && !ESP.restarted);

    reset();
    responses = {
        {302, "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/release-v1.2.4", 0, ""},
        {302, "https://release-assets.githubusercontent.com/path", 0, ""},
        {200, "", 10, ""}
    };
    FirmwareUpdater::checkAtStartup(controls);
    assert(nowMs == 10000 && Update.aborted && !Update.ended && !ESP.restarted);

    reset();
    responses = {
        {302, "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/release-v1.2.4", 0, ""},
        {302, "https://release-assets.githubusercontent.com/path", 0, ""},
        {200, "", 1966081, "test"}
    };
    FirmwareUpdater::checkAtStartup(controls);
    assert(!Update.started && !ESP.restarted);

    reset();
    Update.failWrite = true;
    responses = {
        {302, "https://github.com/SupStr3am/diy_mesh_intercom_esp32/releases/tag/release-v1.2.4", 0, ""},
        {302, "https://release-assets.githubusercontent.com/path", 0, ""},
        {200, "", 4, "test"}
    };
    FirmwareUpdater::checkAtStartup(controls);
    assert(Update.started && Update.aborted && !Update.ended && !ESP.restarted);
}
