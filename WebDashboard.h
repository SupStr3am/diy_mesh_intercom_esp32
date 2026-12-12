#ifndef WEBDASHBOARD_H
#define WEBDASHBOARD_H

#include <Arduino.h>
#include <DNSServer.h>
#include <esp_http_server.h>
#include "HardwareControls.h"
#include "MeshManager.h"

class WebDashboard {
    private:
        struct Snapshot {
            int outputVolume = DEFAULT_VOLUME;
            int micVolume = DEFAULT_VOLUME;
            uint8_t talkGroup = DEFAULT_TALK_GROUP;
            int batteryPercentage = -1;
            bool muted = false;
            uint32_t batteryAgeSeconds = 0;
            uint32_t uptimeSeconds = 0;
            uint8_t channel = 0;
            char mac[18] = {};
        };

        Snapshot snapshot;
        portMUX_TYPE snapshotMux = portMUX_INITIALIZER_UNLOCKED;
        httpd_handle_t server = nullptr;
        DNSServer dnsServer;
        bool dnsRunning = false;
        char portalUrl[32] = {};
        bool apEnabled = false;
        unsigned long lastSnapshotTime = 0;
        unsigned long lastDiagnosticTime = 0;
        uint8_t channel = 0;
        MeshManager* mesh = nullptr;
        HardwareControls* controls = nullptr;
        uint32_t httpRequests = 0;
        uint32_t httpSendErrors = 0;

        bool start(HardwareControls& controls, MeshManager& manager);
        bool stop();
        void recordHttpRequest();
        void recordHttpError(const char* operation, esp_err_t error);
        static esp_err_t servePage(httpd_req_t* request);
        static esp_err_t redirectToPortal(httpd_req_t* request);
        static esp_err_t serveStatus(httpd_req_t* request);
        static esp_err_t serveVolume(httpd_req_t* request);
        static esp_err_t serveTalkGroup(httpd_req_t* request);
        static esp_err_t serveTopology(httpd_req_t* request);

    public:
        bool toggle(HardwareControls& controls, MeshManager& manager);
        bool isEnabled() const { return apEnabled && server != nullptr; }
        void update(const HardwareControls& controls);
};

#endif
