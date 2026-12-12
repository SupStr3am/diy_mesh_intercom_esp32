#include <algorithm>
#include <cassert>
#include <cstring>
#include <string>

using esp_err_t = int;
constexpr int ESP_OK = 0;
constexpr int HTTPD_400_BAD_REQUEST = 400;
constexpr int HTTPD_RESP_USE_STRLEN = -1;

struct httpd_req_t {
    void* user_ctx = nullptr;
    size_t content_len = 0;
    std::string body;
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

class HardwareControls {
public:
    int group = 0;
    bool requestTalkGroupFromWeb(int value) { group = value; return true; }
};
class WebDashboard {
public:
    HardwareControls* controls = nullptr;
    void recordHttpRequest() {}
    void recordHttpError(const char*, int) {}
    static int serveTalkGroup(httpd_req_t*);
};
#include "talk_group_http.inc"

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
}
