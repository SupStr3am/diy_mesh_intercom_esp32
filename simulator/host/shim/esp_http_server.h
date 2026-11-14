#pragma once

#include "Arduino.h"
#include <string>
#include <vector>

struct httpd_req_t {
    void* user_ctx = nullptr;
    std::string type;
    std::string body;
    int status = 200;
};
typedef esp_err_t (*httpd_uri_func)(httpd_req_t*);
struct httpd_uri_t {
    const char* uri = nullptr;
    int method = 0;
    httpd_uri_func handler = nullptr;
    void* user_ctx = nullptr;
};
struct HostHttpServer { std::vector<httpd_uri_t> routes; };
typedef HostHttpServer* httpd_handle_t;
struct httpd_config_t {
    int task_priority = 0;
    int stack_size = 0;
    int max_open_sockets = 0;
    int recv_wait_timeout = 0;
    int send_wait_timeout = 0;
};
#define HTTPD_DEFAULT_CONFIG() httpd_config_t{}
#define HTTP_GET 0
#define HTTPD_500_INTERNAL_SERVER_ERROR 500
#define HTTPD_RESP_USE_STRLEN -1
inline httpd_handle_t host_http_server = nullptr;
inline esp_err_t httpd_start(httpd_handle_t* server, const httpd_config_t*) {
    *server = new HostHttpServer();
    host_http_server = *server;
    return ESP_OK;
}
inline esp_err_t httpd_stop(httpd_handle_t server) {
    delete server;
    host_http_server = nullptr;
    return ESP_OK;
}
inline esp_err_t httpd_register_uri_handler(httpd_handle_t server, const httpd_uri_t* uri) {
    server->routes.push_back(*uri);
    return ESP_OK;
}
inline esp_err_t httpd_resp_set_type(httpd_req_t* request, const char* type) {
    request->type = type;
    return ESP_OK;
}
inline esp_err_t httpd_resp_set_hdr(httpd_req_t*, const char*, const char*) { return ESP_OK; }
inline esp_err_t httpd_resp_send(httpd_req_t* request, const char* body, int length) {
    request->body.assign(body, length);
    return ESP_OK;
}
inline esp_err_t httpd_resp_send_chunk(httpd_req_t* request, const char* body, int length) {
    if (body != nullptr) request->body.append(body, length == HTTPD_RESP_USE_STRLEN ? std::strlen(body) : length);
    return ESP_OK;
}
inline esp_err_t httpd_resp_send_err(httpd_req_t* request, int status, const char* message) {
    request->status = status;
    request->body = message;
    return ESP_OK;
}
