#pragma once
#include "esp_http_server.h"
#ifdef CONFIG_MSO_WAVESHARE
#include "esp_wifi.h"
#include "wifi_config.hpp"
void client_start(const wifi_config_t &);
bool select_client(bool);
void request_scan();
void read_scan(WifiScan &result);
bool save_client(const WifiProfile &profile);
bool save_login(const char *);
void client_status(char (&)[64], char (&)[33], bool &, char (&)[33]);
void client_header(httpd_req_t *, char (&)[64]);
void client_routes(httpd_handle_t);
void add_route(httpd_handle_t, httpd_uri_t);
#else
inline void add_route(httpd_handle_t server, httpd_uri_t uri) {
  ESP_ERROR_CHECK(httpd_register_uri_handler(server, &uri));
}
#endif
