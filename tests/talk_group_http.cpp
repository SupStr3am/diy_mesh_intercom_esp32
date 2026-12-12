#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

using esp_err_t = int;
constexpr int ESP_OK = 0;
constexpr int ESP_FAIL = -1;
constexpr int HTTPD_400_BAD_REQUEST = 400;
constexpr int HTTPD_RESP_USE_STRLEN = -1;

struct httpd_req_t {
    void* user_ctx = nullptr;
    size_t content_len = 0;
    std::string body;
    std::string response;
    size_t offset = 0;
};
int httpd_req_recv(httpd_req_t* req, char* out, size_t count) {
    count = std::min(count, std::min(size_t(2), req->body.size() - req->offset));
    if (!count) return 0;
    memcpy(out, req->body.data() + req->offset, count);
    req->offset += count;
    return static_cast<int>(count);
}
int httpd_resp_send_err(httpd_req_t*, int error, const char*) { return error; }
int httpd_resp_set_type(httpd_req_t*, const char*) { return ESP_OK; }
int httpd_resp_send(httpd_req_t*, const char*, int) { return ESP_OK; }
int httpd_resp_set_hdr(httpd_req_t*, const char*, const char*) { return ESP_OK; }
int httpd_resp_send_chunk(httpd_req_t* req, const char* chunk, int) {
    if (chunk != nullptr) req->response += chunk;
    return ESP_OK;
}

constexpr unsigned long LSA_STATUS_STALE_MS = 30000;
unsigned long millis() { return 5000; }
struct mac_addr { uint8_t bytes[6]; };
struct TopologyIndex { int count; bool incomplete; mac_addr nodes[2]; };
struct TopologyNode {
    mac_addr mac;
    bool direct;
    uint8_t neighborCount;
    mac_addr neighbors[1];
    bool hasStatus;
    unsigned long lastLSATimestamp;
    int8_t battery;
    uint8_t outputVolume;
    uint8_t micVolume;
    uint8_t talkGroup;
    bool muted;
};
class MeshManager {
public:
    void getTopologyIndex(TopologyIndex& index) {
        index = {};
        index.count = 2;
        index.nodes[0].bytes[5] = 1;
        index.nodes[1].bytes[5] = 2;
    }
    bool getTopologyNode(const mac_addr& mac, TopologyNode& node) {
        node = {};
        node.mac = mac;
        node.hasStatus = mac.bytes[5] == 1;
        node.talkGroup = 3;
        return true;
    }
};

class HardwareControls {
public:
    int group = 0;
    bool requestTalkGroupFromWeb(int value) { group = value; return true; }
};
class WebDashboard {
public:
    HardwareControls* controls = nullptr;
    MeshManager* mesh = nullptr;
    void recordHttpRequest() {}
    void recordHttpError(const char*, int) {}
    static int serveTalkGroup(httpd_req_t*);
    static int serveTopology(httpd_req_t*);
};
#include "talk_group_http.inc"
#include "topology_http.inc"

int main() {
    HardwareControls controls;
    WebDashboard dashboard;
    dashboard.controls = &controls;
    httpd_req_t req;
    req.user_ctx = &dashboard;
    req.body = "group=2";
    req.content_len = req.body.size();
    assert(WebDashboard::serveTalkGroup(&req) == ESP_OK && controls.group == 2);
    for (const char* body : {"group=0", "group=4", "group=x", "group=22", "other=1"}) {
        req.body = body;
        req.content_len = req.body.size();
        req.offset = 0;
        assert(WebDashboard::serveTalkGroup(&req) == HTTPD_400_BAD_REQUEST);
        assert(controls.group == 2);
    }
    req.body = "group=";
    req.content_len = 7;
    req.offset = 0;
    assert(WebDashboard::serveTalkGroup(&req) == HTTPD_400_BAD_REQUEST);
    MeshManager mesh;
    dashboard.mesh = &mesh;
    assert(WebDashboard::serveTopology(&req) == ESP_OK);
    std::printf("%s", req.response.c_str());
}
