#include "WebDashboard.h"
#include "DashboardPage.h"
#include "Config.h"
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_heap_caps.h>
#include <cstdio>

extern TaskHandle_t g_audioTaskHandle;
extern TaskHandle_t g_audioRxTaskHandle;

bool WebDashboard::toggle(HardwareControls& controls, MeshManager& manager) {
    return (apEnabled || server != nullptr) ? stop() : start(controls, manager);
}

bool WebDashboard::start(HardwareControls& controls, MeshManager& manager) {
    const size_t passwordLength = strlen(DASHBOARD_AP_PASSWORD);
    if (passwordLength != 0 && (passwordLength < 8 || passwordLength > 63)) {
        Serial.println("Dashboard: DASHBOARD_AP_PASSWORD must be empty or 8-63 printable ASCII characters");
        return false;
    }
    for (size_t i = 0; i < passwordLength; ++i) {
        const unsigned char character = static_cast<unsigned char>(DASHBOARD_AP_PASSWORD[i]);
        if (character < 0x20 || character > 0x7e) {
            Serial.println("Dashboard: DASHBOARD_AP_PASSWORD must contain only printable ASCII characters");
            return false;
        }
    }

    mesh = &manager;
    this->controls = &controls;
    Serial.printf("Dashboard before AP: heap_free=%u heap_largest=%u\n",
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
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
    if (!WiFi.softAP(ssid, passwordLength == 0 ? nullptr : DASHBOARD_AP_PASSWORD, channel, 0, 1)) {
        Serial.println("Dashboard: access point failed to start");
        apEnabled = true;
        stop();
        return false;
    }
    apEnabled = true;
    if (passwordLength == 0) {
        Serial.println("Dashboard: warning: access point is open (no password)");
    }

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
    config.send_wait_timeout = 2;
    config.uri_match_fn = httpd_uri_match_wildcard;
    err = httpd_start(&server, &config);
    if (err != ESP_OK) {
        Serial.printf("Dashboard: HTTP server failed to start: %d\n", (int)err);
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
    httpd_uri_t captivePortal = {};
    captivePortal.uri = "/*";
    captivePortal.method = HTTP_GET;
    captivePortal.handler = redirectToPortal;
    captivePortal.user_ctx = this;
    err = httpd_register_uri_handler(server, &page);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &status);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &topology);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &volume);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &captivePortal);
    if (err != ESP_OK) {
        Serial.printf("Dashboard: HTTP route registration failed: %d\n", (int)err);
        stop();
        return false;
    }
    if (!dnsServer.start(53, "*", apIp)) {
        Serial.println("Dashboard: captive portal DNS server failed to start");
        stop();
        return false;
    }
    dnsRunning = true;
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

void WebDashboard::recordHttpError() {
    portENTER_CRITICAL(&snapshotMux);
    ++httpSendErrors;
    portEXIT_CRITICAL(&snapshotMux);
}

esp_err_t WebDashboard::servePage(httpd_req_t* request) {
    WebDashboard* dashboard = static_cast<WebDashboard*>(request->user_ctx);
    dashboard->recordHttpRequest();
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    const esp_err_t err = httpd_resp_send(request, DASHBOARD_PAGE, sizeof(DASHBOARD_PAGE) - 1);
    if (err != ESP_OK) dashboard->recordHttpError();
    return err;
}

esp_err_t WebDashboard::redirectToPortal(httpd_req_t* request) {
    WebDashboard* dashboard = static_cast<WebDashboard*>(request->user_ctx);
    dashboard->recordHttpRequest();
    esp_err_t err = httpd_resp_set_status(request, "302 Found");
    if (err == ESP_OK) err = httpd_resp_set_hdr(request, "Location", dashboard->portalUrl);
    if (err == ESP_OK) err = httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    if (err == ESP_OK) err = httpd_resp_send(request, nullptr, 0);
    if (err != ESP_OK) dashboard->recordHttpError();
    return err;
}

esp_err_t WebDashboard::serveStatus(httpd_req_t* request) {
    WebDashboard* dashboard = static_cast<WebDashboard*>(request->user_ctx);
    dashboard->recordHttpRequest();
    Snapshot current;
    portENTER_CRITICAL(&dashboard->snapshotMux);
    current = dashboard->snapshot;
    portEXIT_CRITICAL(&dashboard->snapshotMux);
    char json[256];
    const int length = snprintf(json, sizeof(json),
        "{\"mac\":\"%s\",\"channel\":%u,\"output\":%d,\"mic\":%d,"
        "\"minVolume\":%d,\"maxVolume\":%d,\"muted\":%s,\"battery\":%d,\"batteryAge\":%lu,\"uptime\":%lu}",
        current.mac, current.channel, current.outputVolume, current.micVolume, MIN_VOLUME, MAX_VOLUME,
        current.muted ? "true" : "false", current.batteryPercentage,
        (unsigned long)current.batteryAgeSeconds, (unsigned long)current.uptimeSeconds);
    if (length < 0 || static_cast<size_t>(length) >= sizeof(json)) {
        Serial.println("Dashboard: status response overflow");
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Status unavailable");
    }

    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    const esp_err_t err = httpd_resp_send(request, json, length);
    if (err != ESP_OK) dashboard->recordHttpError();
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
    if (err != ESP_OK) dashboard->recordHttpError();
    return err;
}

esp_err_t WebDashboard::serveTopology(httpd_req_t* request) {
    WebDashboard* dashboard = static_cast<WebDashboard*>(request->user_ctx);
    dashboard->recordHttpRequest();
    // The HTTP server handles requests in one task; keep this large snapshot off its stack.
    static TopologySnapshot topology;
    dashboard->mesh->getTopologySnapshot(topology);
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    if (httpd_resp_send_chunk(request, "{\"nodes\":[", HTTPD_RESP_USE_STRLEN) != ESP_OK) {
        dashboard->recordHttpError();
        return ESP_FAIL;
    }
    for (int i = 0; i < topology.count; ++i) {
        const TopologyNode& node = topology.nodes[i];
        char buffer[96];
        snprintf(buffer, sizeof(buffer),
                 "%s{\"mac\":\"%02X:%02X:%02X:%02X:%02X:%02X\",\"direct\":%s,\"neighbors\":[",
                 i ? "," : "", node.mac.bytes[0], node.mac.bytes[1], node.mac.bytes[2],
                 node.mac.bytes[3], node.mac.bytes[4], node.mac.bytes[5], node.direct ? "true" : "false");
        if (httpd_resp_send_chunk(request, buffer, HTTPD_RESP_USE_STRLEN) != ESP_OK) {
            dashboard->recordHttpError();
            return ESP_FAIL;
        }
        for (int j = 0; j < node.neighborCount; ++j) {
            const uint8_t* mac = node.neighbors[j].bytes;
            snprintf(buffer, sizeof(buffer), "%s\"%02X:%02X:%02X:%02X:%02X:%02X\"",
                     j ? "," : "", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
            if (httpd_resp_send_chunk(request, buffer, HTTPD_RESP_USE_STRLEN) != ESP_OK) {
                dashboard->recordHttpError();
                return ESP_FAIL;
            }
        }
        if (httpd_resp_send_chunk(request, "]}", HTTPD_RESP_USE_STRLEN) != ESP_OK) {
            dashboard->recordHttpError();
            return ESP_FAIL;
        }
    }
    esp_err_t err = httpd_resp_send_chunk(request, "]}", HTTPD_RESP_USE_STRLEN);
    if (err == ESP_OK) err = httpd_resp_send_chunk(request, nullptr, 0);
    if (err != ESP_OK) dashboard->recordHttpError();
    return err;
}
