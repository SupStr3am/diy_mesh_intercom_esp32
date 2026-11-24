#include <cassert>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include "../DashboardPage.h"
#include "../DashboardPageCompressed.h"
#include "../DashboardEncoding.h"

using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
constexpr esp_err_t ESP_FAIL = -1;

struct httpd_req_t {
    void* user_ctx = nullptr;
    std::string acceptEncoding;
    std::string contentType;
    std::map<std::string, std::string> headers;
    std::string body;
    bool failHeaderRead = false;
    bool failResponseHeader = false;
    bool failSend = false;
};

struct SerialType {
    template<class... T> void printf(const char*, T...) {}
} Serial;

size_t httpd_req_get_hdr_value_len(httpd_req_t* request, const char*) {
    return request->acceptEncoding.size();
}

esp_err_t httpd_req_get_hdr_value_str(httpd_req_t* request, const char*, char* out, size_t size) {
    if (request->failHeaderRead || request->acceptEncoding.size() >= size) return ESP_FAIL;
    memcpy(out, request->acceptEncoding.c_str(), request->acceptEncoding.size() + 1);
    return ESP_OK;
}

esp_err_t httpd_resp_set_type(httpd_req_t* request, const char* type) {
    request->contentType = type;
    return ESP_OK;
}

esp_err_t httpd_resp_set_hdr(httpd_req_t* request, const char* name, const char* value) {
    if (request->failResponseHeader) return ESP_FAIL;
    request->headers[name] = value;
    return ESP_OK;
}

esp_err_t httpd_resp_send(httpd_req_t* request, const char* data, size_t size) {
    if (request->failSend) return ESP_FAIL;
    request->body.assign(data, size);
    return ESP_OK;
}

class WebDashboard {
public:
    int requests = 0;
    int errors = 0;
    void recordHttpRequest() { ++requests; }
    void recordHttpError(const char*, esp_err_t) { ++errors; }
    static esp_err_t servePage(httpd_req_t* request);
};

#include "dashboard_serve_page.inc"

int main() {
    WebDashboard dashboard;
    httpd_req_t request;
    request.user_ctx = &dashboard;
    request.acceptEncoding = "gzip, deflate";
    assert(WebDashboard::servePage(&request) == ESP_OK);
    assert(request.contentType == "text/html; charset=utf-8");
    assert(request.headers["Content-Encoding"] == "gzip");
    assert(request.headers["Vary"] == "Accept-Encoding");
    assert(request.headers["Cache-Control"] == "no-store");
    assert(request.body.size() == sizeof(DASHBOARD_PAGE_GZIP));
    assert(memcmp(request.body.data(), DASHBOARD_PAGE_GZIP, request.body.size()) == 0);

    for (const char* encoding : {"", "gzip;q=0", "br"}) {
        request = {};
        request.user_ctx = &dashboard;
        request.acceptEncoding = encoding;
        assert(WebDashboard::servePage(&request) == ESP_OK);
        assert(request.headers.count("Content-Encoding") == 0);
        assert(request.body == DASHBOARD_PAGE);
    }

    request = {};
    request.user_ctx = &dashboard;
    request.acceptEncoding = "gzip";
    request.failHeaderRead = true;
    assert(WebDashboard::servePage(&request) == ESP_OK && request.body == DASHBOARD_PAGE);

    request = {};
    request.user_ctx = &dashboard;
    request.acceptEncoding = std::string(128, 'x');
    assert(WebDashboard::servePage(&request) == ESP_OK && request.body == DASHBOARD_PAGE);

    request = {};
    request.user_ctx = &dashboard;
    request.failResponseHeader = true;
    assert(WebDashboard::servePage(&request) == ESP_FAIL && request.body.empty());

    request = {};
    request.user_ctx = &dashboard;
    request.failSend = true;
    assert(WebDashboard::servePage(&request) == ESP_FAIL);
    assert(dashboard.errors == 2 && dashboard.requests == 8);
}
