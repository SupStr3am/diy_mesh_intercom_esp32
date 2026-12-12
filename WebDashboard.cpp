#include "WebDashboard.h"
#include "DashboardPage.h"
#include "DashboardPageCompressed.h"
#include "DashboardEncoding.h"
#include "Config.h"
#include "DeviceSettings.h"
#include "FirmwareVersion.h"
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_heap_caps.h>
#include <cstdio>

extern TaskHandle_t g_audioTaskHandle;
extern TaskHandle_t g_audioRxTaskHandle;
extern volatile uint32_t g_decoderFailures;

constexpr uint32_t dashboardPageHash() {
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < sizeof(DASHBOARD_PAGE) - 1; ++i) {
        hash = (hash ^ static_cast<uint8_t>(DASHBOARD_PAGE[i])) * 16777619u;
    }
    return hash;
}

static_assert(dashboardPageHash() == DASHBOARD_PAGE_HASH,
              "Dashboard HTML changed; run node tools/generate-dashboard.cjs");

static void logDashboardHeap(const char* stage) {
    Serial.printf("Dashboard %s: heap_free=%u heap_largest=%u\n", stage,
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
}

bool WebDashboard::toggle(HardwareControls& controls, MeshManager& manager) {
    return (apEnabled || server != nullptr) ? stop() : start(controls, manager);
}

bool WebDashboard::start(HardwareControls& controls, MeshManager& manager) {
    char password[64] = {};
    if (!DeviceSettings::readDashboardPassword(password, sizeof(password))) return false;

    mesh = &manager;
    this->controls = &controls;
    logDashboardHeap("before AP");
    wifi_second_chan_t secondary;
    esp_err_t err = esp_wifi_get_channel(&channel, &secondary);
    if (err != ESP_OK) {
        Serial.printf("Dashboard: could not read Wi-Fi channel: %d\n", (int)err);
        return false;
    }

    char ssid[16];
    snprintf(ssid, sizeof(ssid), "IC_%02X%02X%02X%02X%02X%02X",
             DEVICE_MAC.bytes[0], DEVICE_MAC.bytes[1], DEVICE_MAC.bytes[2],
             DEVICE_MAC.bytes[3], DEVICE_MAC.bytes[4], DEVICE_MAC.bytes[5]);
    if (!WiFi.softAP(ssid, password, channel, 0, 1)) {
        Serial.println("Dashboard: access point failed to start");
        logDashboardHeap("AP start failed");
        apEnabled = true;
        stop();
        return false;
    }
    apEnabled = true;
    logDashboardHeap("after AP");
    uint8_t activeChannel;
    err = esp_wifi_get_channel(&activeChannel, &secondary);
    if (err != ESP_OK || activeChannel != channel) {
        Serial.println("Dashboard: Wi-Fi channel changed; stopping access point");
        stop();
        if (esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE) != ESP_OK) {
            Serial.println("Dashboard: failed to restore mesh channel");
        }
        return false;
    }

    const IPAddress apIp = WiFi.softAPIP();
    if (!WiFi.softAPConfig(apIp, apIp, WiFi.softAPSubnetMask(), IPAddress(0, 0, 0, 0), apIp)) {
        Serial.println("Dashboard: failed to configure captive portal DNS for DHCP");
        stop();
        return false;
    }
    snprintf(portalUrl, sizeof(portalUrl), "http://%s/", apIp.toString().c_str());

    lastSnapshotTime = millis() - 200;
    update(controls);
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.task_priority = 1;
    config.stack_size = 4096;
    config.max_open_sockets = 4;
    config.recv_wait_timeout = 2;
    config.uri_match_fn = httpd_uri_match_wildcard;
    err = httpd_start(&server, &config);
    if (err != ESP_OK) {
        Serial.printf("Dashboard: HTTP server failed to start: %d\n", (int)err);
        logDashboardHeap("HTTP start failed");
        server = nullptr;
        stop();
        return false;
    }

    httpd_uri_t page = {};
    page.uri = "/";
    page.method = HTTP_GET;
    page.handler = servePage;
    page.user_ctx = this;
    httpd_uri_t status = {};
    status.uri = "/api/status";
    status.method = HTTP_GET;
    status.handler = serveStatus;
    status.user_ctx = this;
    httpd_uri_t topology = {};
    topology.uri = "/api/topology";
    topology.method = HTTP_GET;
    topology.handler = serveTopology;
    topology.user_ctx = this;
    httpd_uri_t volume = {};
    volume.uri = "/api/volume";
    volume.method = HTTP_POST;
    volume.handler = serveVolume;
    volume.user_ctx = this;
    httpd_uri_t talkGroup = {};
    talkGroup.uri = "/api/talk-group";
    talkGroup.method = HTTP_POST;
    talkGroup.handler = serveTalkGroup;
    talkGroup.user_ctx = this;
    httpd_uri_t captivePortal = {};
    captivePortal.uri = "/*";
    captivePortal.method = HTTP_GET;
    captivePortal.handler = redirectToPortal;
    captivePortal.user_ctx = this;
    err = httpd_register_uri_handler(server, &page);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &status);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &topology);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &volume);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &talkGroup);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &captivePortal);
    if (err != ESP_OK) {
        Serial.printf("Dashboard: HTTP route registration failed: %d\n", (int)err);
        logDashboardHeap("HTTP route registration failed");
        stop();
        return false;
    }
    if (!dnsServer.start(53, "*", apIp)) {
        Serial.println("Dashboard: captive portal DNS server failed to start");
        logDashboardHeap("DNS start failed");
        stop();
        return false;
    }
    dnsRunning = true;
    logDashboardHeap("ready");
    Serial.printf("Dashboard enabled: %s, http://%s/ (channel %u)\n",
                  ssid, WiFi.softAPIP().toString().c_str(), channel);
    lastDiagnosticTime = millis();
    return true;
}

bool WebDashboard::stop() {
    if (server != nullptr) {
        const esp_err_t err = httpd_stop(server);
        if (err != ESP_OK) {
            Serial.printf("Dashboard: HTTP server failed to stop: %d\n", (int)err);
            return false;
        }
        server = nullptr;
    }
    if (dnsRunning) {
        dnsServer.stop();
        dnsRunning = false;
    }
    if (apEnabled) {
        if (!WiFi.enableAP(false)) {
            Serial.println("Dashboard: access point failed to stop");
            return false;
        }
        apEnabled = false;
    }
    Serial.println("Dashboard disabled");
    return true;
}

void WebDashboard::update(const HardwareControls& controls) {
    if (!apEnabled) return;
    if (dnsRunning) dnsServer.processNextRequest();
    const unsigned long now = millis();
    if (server != nullptr && now - lastDiagnosticTime >= 5000) {
        lastDiagnosticTime = now;
        uint8_t activeChannel = 0;
        wifi_second_chan_t secondary;
        const esp_err_t err = esp_wifi_get_channel(&activeChannel, &secondary);
        MeshDiagnostics counters;
        mesh->getDiagnostics(counters);
        uint32_t requests;
        uint32_t sendErrors;
        portENTER_CRITICAL(&snapshotMux);
        requests = httpRequests;
        sendErrors = httpSendErrors;
        portEXIT_CRITICAL(&snapshotMux);
        if (err != ESP_OK) {
            Serial.printf("Dashboard: channel query failed: %d\n", (int)err);
        } else {
            Serial.printf("Dashboard diagnostics: channel=%u expected=%u clients=%u health_rx=%lu audio_rx=%lu audio_send_errors=%lu heap_free=%u heap_largest=%u tx_stack_free=%u rx_stack_free=%u http_requests=%lu http_send_errors=%lu\n",
                          activeChannel, channel, WiFi.softAPgetStationNum(),
                          (unsigned long)counters.healthReceived, (unsigned long)counters.audioReceived,
                          (unsigned long)counters.audioSendErrors,
                          (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                          (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                          (unsigned)uxTaskGetStackHighWaterMark(g_audioTaskHandle),
                          (unsigned)uxTaskGetStackHighWaterMark(g_audioRxTaskHandle),
                          (unsigned long)requests, (unsigned long)sendErrors);
        }
    }
    if (now - lastSnapshotTime < 200) return;
    lastSnapshotTime = now;
    Snapshot current;
    current.outputVolume = controls.getOutputVolume();
    current.micVolume = controls.getMicVolume();
    current.talkGroup = controls.getTalkGroup();
    current.muted = controls.isMicMuted();
    current.batteryPercentage = controls.getCachedBatteryPercentage();
    current.batteryAgeSeconds = (now - controls.getBatteryReadingTime()) / 1000;
    current.uptimeSeconds = now / 1000;
    current.channel = channel;
    snprintf(current.mac, sizeof(current.mac), "%02X:%02X:%02X:%02X:%02X:%02X",
             DEVICE_MAC.bytes[0], DEVICE_MAC.bytes[1], DEVICE_MAC.bytes[2],
             DEVICE_MAC.bytes[3], DEVICE_MAC.bytes[4], DEVICE_MAC.bytes[5]);
    portENTER_CRITICAL(&snapshotMux);
    snapshot = current;
    portEXIT_CRITICAL(&snapshotMux);
}

void WebDashboard::recordHttpRequest() {
    portENTER_CRITICAL(&snapshotMux);
    ++httpRequests;
    portEXIT_CRITICAL(&snapshotMux);
}

void WebDashboard::recordHttpError(const char* operation, esp_err_t error) {
    portENTER_CRITICAL(&snapshotMux);
    ++httpSendErrors;
    portEXIT_CRITICAL(&snapshotMux);
    Serial.printf("Dashboard: %s failed: %d\n", operation, (int)error);
    logDashboardHeap("HTTP failure");
}

esp_err_t WebDashboard::servePage(httpd_req_t* request) {
    WebDashboard* dashboard = static_cast<WebDashboard*>(request->user_ctx);
    dashboard->recordHttpRequest();
    char encoding[128];
    bool gzip = false;
    const size_t encodingLength = httpd_req_get_hdr_value_len(request, "Accept-Encoding");
    if (encodingLength > 0 && encodingLength < sizeof(encoding)) {
        const esp_err_t headerErr = httpd_req_get_hdr_value_str(request, "Accept-Encoding", encoding, sizeof(encoding));
        if (headerErr == ESP_OK) gzip = acceptsGzip(encoding);
        else Serial.printf("Dashboard: Accept-Encoding read failed: %d\n", (int)headerErr);
    }
    esp_err_t err = httpd_resp_set_type(request, "text/html; charset=utf-8");
    if (err == ESP_OK) err = httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    if (err == ESP_OK) err = httpd_resp_set_hdr(request, "Vary", "Accept-Encoding");
    if (err == ESP_OK && gzip) err = httpd_resp_set_hdr(request, "Content-Encoding", "gzip");
    if (err == ESP_OK) {
        err = gzip
            ? httpd_resp_send(request, reinterpret_cast<const char*>(DASHBOARD_PAGE_GZIP), sizeof(DASHBOARD_PAGE_GZIP))
            : httpd_resp_send(request, DASHBOARD_PAGE, sizeof(DASHBOARD_PAGE) - 1);
    }
    if (err != ESP_OK) {
        dashboard->recordHttpError("page response", err);
    }
    return err;
}

esp_err_t WebDashboard::redirectToPortal(httpd_req_t* request) {
    WebDashboard* dashboard = static_cast<WebDashboard*>(request->user_ctx);
    dashboard->recordHttpRequest();
    esp_err_t err = httpd_resp_set_status(request, "302 Found");
    if (err == ESP_OK) err = httpd_resp_set_hdr(request, "Location", dashboard->portalUrl);
    if (err == ESP_OK) err = httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    if (err == ESP_OK) err = httpd_resp_send(request, nullptr, 0);
    if (err != ESP_OK) dashboard->recordHttpError("portal redirect", err);
    return err;
}

esp_err_t WebDashboard::serveStatus(httpd_req_t* request) {
    WebDashboard* dashboard = static_cast<WebDashboard*>(request->user_ctx);
    dashboard->recordHttpRequest();
    Snapshot current;
    portENTER_CRITICAL(&dashboard->snapshotMux);
    current = dashboard->snapshot;
    portEXIT_CRITICAL(&dashboard->snapshotMux);
    FirmwareVersion version;
    const char* firmware = runningFirmwareVersion();
    if (!parseFirmwareVersion(firmware, version)) firmware = firmware[0] ? "invalid" : "unversioned";
    char json[448];
    // Memory figures let the heap be checked from a phone when no serial console is reachable.
    const int length = snprintf(json, sizeof(json),
        "{\"mac\":\"%s\",\"channel\":%u,\"output\":%d,\"mic\":%d,\"talkGroup\":%u,"
        "\"minVolume\":%d,\"maxVolume\":%d,\"muted\":%s,\"battery\":%d,\"batteryAge\":%lu,\"uptime\":%lu,"
        "\"heapFree\":%u,\"heapLargest\":%u,\"heapMinFree\":%u,\"txStackFree\":%u,\"rxStackFree\":%u,"
        "\"peers\":%d,\"decoderFailures\":%lu,\"firmware\":\"%s\"}",
        current.mac, current.channel, current.outputVolume, current.micVolume,
        static_cast<unsigned>(current.talkGroup), MIN_VOLUME, MAX_VOLUME,
        current.muted ? "true" : "false", current.batteryPercentage,
        (unsigned long)current.batteryAgeSeconds, (unsigned long)current.uptimeSeconds,
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT),
        (unsigned)uxTaskGetStackHighWaterMark(g_audioTaskHandle),
        (unsigned)uxTaskGetStackHighWaterMark(g_audioRxTaskHandle),
        dashboard->mesh->getPeerCount(), (unsigned long)g_decoderFailures, firmware);
    if (length < 0 || static_cast<size_t>(length) >= sizeof(json)) {
        Serial.println("Dashboard: status response overflow");
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Status unavailable");
    }

    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    const esp_err_t err = httpd_resp_send(request, json, length);
    if (err != ESP_OK) dashboard->recordHttpError("status response", err);
    return err;
}

esp_err_t WebDashboard::serveTalkGroup(httpd_req_t* request) {
    WebDashboard* dashboard = static_cast<WebDashboard*>(request->user_ctx);
    dashboard->recordHttpRequest();
    if (dashboard->controls == nullptr || request->content_len != 7) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid talk group update");
    }
    char body[7];
    size_t received = 0;
    while (received < sizeof(body)) {
        const int result = httpd_req_recv(request, body + received, sizeof(body) - received);
        if (result <= 0) {
            return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Incomplete talk group update");
        }
        received += static_cast<size_t>(result);
    }
    if (memcmp(body, "group=", 6) != 0 || body[6] < '1' || body[6] > '3' ||
        !dashboard->controls->requestTalkGroupFromWeb(body[6] - '0')) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid talk group");
    }
    httpd_resp_set_type(request, "text/plain");
    const esp_err_t err = httpd_resp_send(request, "OK", HTTPD_RESP_USE_STRLEN);
    if (err != ESP_OK) dashboard->recordHttpError("talk group response", err);
    return err;
}

esp_err_t WebDashboard::serveVolume(httpd_req_t* request) {
    WebDashboard* dashboard = static_cast<WebDashboard*>(request->user_ctx);
    dashboard->recordHttpRequest();

    constexpr size_t BODY_CAPACITY = 16;
    if (dashboard->controls == nullptr || request->content_len == 0 ||
        request->content_len >= BODY_CAPACITY) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid volume update");
    }

    char body[BODY_CAPACITY];
    size_t received = 0;
    while (received < request->content_len) {
        const int result = httpd_req_recv(
            request, body + received, request->content_len - received);
        if (result <= 0) {
            return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Incomplete volume update");
        }
        received += static_cast<size_t>(result);
    }
    body[received] = '\0';

    bool isOutput;
    size_t valueOffset;
    if (received >= 7 && memcmp(body, "output=", 7) == 0) {
        isOutput = true;
        valueOffset = 7;
    } else if (received >= 4 && memcmp(body, "mic=", 4) == 0) {
        isOutput = false;
        valueOffset = 4;
    } else {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Expected output or mic volume");
    }

    const size_t digitCount = received - valueOffset;
    if (digitCount == 0 || digitCount > 2) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid volume value");
    }
    int volume = 0;
    for (size_t i = valueOffset; i < received; ++i) {
        if (body[i] < '0' || body[i] > '9') {
            return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid volume value");
        }
        volume = volume * 10 + (body[i] - '0');
    }
    if (volume < MIN_VOLUME || volume > MAX_VOLUME) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Volume out of range");
    }

    const bool accepted = isOutput
        ? dashboard->controls->requestOutputVolumeFromWeb(volume)
        : dashboard->controls->requestMicVolumeFromWeb(volume);
    if (!accepted) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Volume update rejected");
    }

    httpd_resp_set_type(request, "text/plain");
    const esp_err_t err = httpd_resp_send(request, "OK", HTTPD_RESP_USE_STRLEN);
    if (err != ESP_OK) dashboard->recordHttpError("volume response", err);
    return err;
}

esp_err_t WebDashboard::serveTopology(httpd_req_t* request) {
    WebDashboard* dashboard = static_cast<WebDashboard*>(request->user_ctx);
    dashboard->recordHttpRequest();
    // Keep only an index and one node on the HTTP stack; never hold the mesh lock while sending.
    TopologyIndex topology;
    dashboard->mesh->getTopologyIndex(topology);
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    char header[96];
    snprintf(header, sizeof(header), "{\"incomplete\":%s,\"staleAfter\":%lu,\"nodes\":[",
             topology.incomplete ? "true" : "false", LSA_STATUS_STALE_MS / 1000);
    esp_err_t err = httpd_resp_send_chunk(request, header, HTTPD_RESP_USE_STRLEN);
    if (err != ESP_OK) {
        dashboard->recordHttpError("topology response", err);
        return ESP_FAIL;
    }
    bool first = true;
    for (int i = 0; i < topology.count; ++i) {
        TopologyNode node;
        if (!dashboard->mesh->getTopologyNode(topology.nodes[i], node)) continue;
        const unsigned long now = millis();
        char buffer[192];
        snprintf(buffer, sizeof(buffer),
                 "%s{\"mac\":\"%02X:%02X:%02X:%02X:%02X:%02X\",\"direct\":%s,\"neighbors\":[",
                 first ? "" : ",", node.mac.bytes[0], node.mac.bytes[1], node.mac.bytes[2],
                 node.mac.bytes[3], node.mac.bytes[4], node.mac.bytes[5], node.direct ? "true" : "false");
        first = false;
        err = httpd_resp_send_chunk(request, buffer, HTTPD_RESP_USE_STRLEN);
        if (err != ESP_OK) {
            dashboard->recordHttpError("topology response", err);
            return ESP_FAIL;
        }
        for (int j = 0; j < node.neighborCount; ++j) {
            const uint8_t* mac = node.neighbors[j].bytes;
            snprintf(buffer, sizeof(buffer), "%s\"%02X:%02X:%02X:%02X:%02X:%02X\"",
                     j ? "," : "", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
            err = httpd_resp_send_chunk(request, buffer, HTTPD_RESP_USE_STRLEN);
            if (err != ESP_OK) {
                dashboard->recordHttpError("topology response", err);
                return ESP_FAIL;
            }
        }
        if (node.hasStatus) {
            snprintf(buffer, sizeof(buffer),
                     "],\"age\":%lu,\"battery\":%d,\"output\":%u,\"mic\":%u,\"talkGroup\":%u,\"muted\":%s}",
                     (now - node.lastLSATimestamp) / 1000, (int)node.battery,
                     (unsigned)node.outputVolume, (unsigned)node.micVolume,
                     (unsigned)node.talkGroup,
                     node.muted ? "true" : "false");
        } else {
            snprintf(buffer, sizeof(buffer),
                     "],\"age\":null,\"battery\":null,\"output\":null,\"mic\":null,\"talkGroup\":null,\"muted\":null}");
        }
        err = httpd_resp_send_chunk(request, buffer, HTTPD_RESP_USE_STRLEN);
        if (err != ESP_OK) {
            dashboard->recordHttpError("topology response", err);
            return ESP_FAIL;
        }
    }
    err = httpd_resp_send_chunk(request, "]}", HTTPD_RESP_USE_STRLEN);
    if (err == ESP_OK) err = httpd_resp_send_chunk(request, nullptr, 0);
    if (err != ESP_OK) dashboard->recordHttpError("topology response", err);
    return err;
}
