#include "WebDashboard.h"
#include "WiFi.h"
#include "esp_wifi.h"
#include <cassert>
#include <cstring>

HardwareSerial Serial;
TaskHandle_t g_audioTaskHandle = nullptr;
TaskHandle_t g_audioRxTaskHandle = nullptr;
WiFiClass WiFi;
mac_addr DEVICE_MAC = {{0x02, 0x11, 0x22, 0x33, 0x44, 0x55}};
MeshManager::MeshManager() {}
void MeshManager::getDiagnostics(MeshDiagnostics& out) { out = {}; }
void MeshManager::getTopologySnapshot(TopologySnapshot& out) {
    out = {};
    out.count = 1;
    out.nodes[0].mac = {{0x02, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE}};
    out.nodes[0].direct = true;
    out.nodes[0].neighborCount = 1;
    out.nodes[0].neighbors[0] = {{0x02, 0x11, 0x22, 0x33, 0x44, 0x55}};
}
static uint32_t now = 1000;
static int pins[64];
static int leds[64];

void HardwareSerial::println(const char*) {}
void HardwareSerial::print(const char*) {}
int HardwareSerial::printf(const char*, ...) { return 0; }
uint32_t host_millis() { return now; }
void host_start_wifi() {}
bool host_wifi_started() { return true; }
uint32_t host_adc_millivolts(int) { return 1050; }
void pinMode(int, int) {}
int digitalRead(int pin) { return pins[pin]; }
void analogWrite(int pin, int value) { leds[pin] = value; }

static void press(HardwareControls& controls) {
    pins[PIN_ENCODER_SW] = LOW;
    controls.update();
    now += 6;
    controls.update();
    pins[PIN_ENCODER_SW] = HIGH;
    controls.update();
    now += 6;
    controls.update();
    now += 50;
}

static httpd_req_t request(const char* path) {
    assert(host_http_server != nullptr);
    for (const auto& route : host_http_server->routes) {
        if (std::strcmp(route.uri, path) == 0) {
            httpd_req_t result;
            result.user_ctx = route.user_ctx;
            assert(route.handler(&result) == ESP_OK);
            return result;
        }
    }
    assert(false);
    return {};
}

int main() {
    for (int& pin : pins) pin = HIGH;
    HardwareControls controls;
    controls.init();
    WebDashboard dashboard;
    MeshManager mesh;
    assert(!dashboard.isEnabled());
    for (int i = 0; i < 3; ++i) {
        press(controls);
        assert(!controls.takeWebToggleRequest());
    }
    press(controls);
    assert(controls.takeWebToggleRequest());
    host_wifi_channel = 6;
    assert(dashboard.toggle(controls, mesh));
    assert(dashboard.isEnabled());
    assert(WiFi.apSsid == "IC_021122334455");
    assert(WiFi.apChannel == 6);
    assert(WiFi.apOpen && WiFi.apMaxConnections == 1);
    assert(request("/").type == "text/html; charset=utf-8");
    assert(request("/").body.find("Device status") != std::string::npos);
    httpd_req_t status = request("/api/status");
    assert(status.type == "application/json");
    assert(status.body.find("\"mac\":\"02:11:22:33:44:55\"") != std::string::npos);
    assert(status.body.find("\"channel\":6") != std::string::npos);
    assert(status.body.find("\"output\":25") != std::string::npos);
    assert(status.body.find("\"muted\":true") != std::string::npos);
    assert(status.body.find("\"battery\":-1") != std::string::npos);
    httpd_req_t topology = request("/api/topology");
    assert(topology.body == "{\"nodes\":[{\"mac\":\"02:AA:BB:CC:DD:EE\",\"direct\":true,\"neighbors\":[\"02:11:22:33:44:55\"]}]}");

    press(controls);
    assert(!controls.takeWebToggleRequest());
    controls.flashWebEnabled();
    for (int step = 0; step < 8; ++step) {
        controls.update();
        const int expected = step % 2 == 0 ? MAX_LED_BRIGHTNESS : 0;
        assert(leds[PIN_LED_1] == expected && leds[PIN_LED_2] == expected && leds[PIN_LED_3] == expected);
        now += 150;
    }
    controls.update();
    assert(leds[PIN_LED_1] == 0 && leds[PIN_LED_2] == 0 && leds[PIN_LED_3] == 0);

    now += 600;
    press(controls);
    pins[PIN_ENCODER_CLK] = LOW; controls.update();
    pins[PIN_ENCODER_DT] = LOW; controls.update();
    pins[PIN_ENCODER_CLK] = HIGH; controls.update();
    pins[PIN_ENCODER_DT] = HIGH; controls.update();
    assert(controls.getOutputVolume() == 26);
    now += 200;
    dashboard.update(controls);
    assert(request("/api/status").body.find("\"output\":26") != std::string::npos);

    now += 600;
    for (int i = 0; i < 4; ++i) press(controls);
    assert(controls.takeWebToggleRequest());
    assert(dashboard.toggle(controls, mesh));
    assert(!dashboard.isEnabled() && !WiFi.apEnabled && host_http_server == nullptr);
    assert(host_wifi_channel == 6);

    WiFi.failApStart = true;
    assert(!dashboard.toggle(controls, mesh));
    assert(!dashboard.isEnabled() && !WiFi.apEnabled);
    WiFi.failApStart = false;
    assert(dashboard.toggle(controls, mesh));
    WiFi.failApStop = true;
    assert(!dashboard.toggle(controls, mesh));
    assert(WiFi.apEnabled && !dashboard.isEnabled());
    WiFi.failApStop = false;
    assert(dashboard.toggle(controls, mesh));
    assert(!WiFi.apEnabled);
}
