#include "network.hpp"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "lwip/sockets.h"
#include "mbedtls/base64.h"
#include "nvs.h"
#include "wifi_config.hpp"
#include <cstdio>
#include <mutex>

namespace {
std::mutex lock;
WifiProfile saved{};
unsigned revision;
WifiScan scan;
TaskHandle_t clientTask;
// The Wi-Fi worker can wait for the radio while touch and USB keep running.
void scan_networks() {
  WifiScan result;
  uint16_t count = 0;
  if (esp_wifi_scan_start(nullptr, true) != ESP_OK) {
    result.failed = true;
  } else {
    result.failed = esp_wifi_scan_get_ap_num(&count) != ESP_OK;
    // ESP-IDF returns strongest first. Release all remaining records even on
    // error.
    for (unsigned i = 0; i < count && result.count < 20; i++) {
      wifi_ap_record_t ap{};
      if (esp_wifi_scan_get_ap_record(&ap) != ESP_OK) {
        result.failed = true;
        break;
      }
      switch (ap.authmode) {
      case WIFI_AUTH_WPA_WPA2_PSK:
      case WIFI_AUTH_WPA2_PSK:
      case WIFI_AUTH_WPA2_WPA3_PSK:
      case WIFI_AUTH_WPA3_PSK:
        result.add(reinterpret_cast<const char *>(ap.ssid), ap.rssi,
                   ap.authmode == WIFI_AUTH_WPA3_PSK);
        break;
      default:
        break;
      }
    }
    esp_wifi_clear_ap_list();
  }
  std::lock_guard guard(lock);
  scan = result;
}
char state[64] = "Access point only", login[33], auth[64];
bool online, useClient;
wifi_config_t accessPoint{};
bool radioStarted;
// The worker is the sole radio owner after startup. Configure the AP key
// before starting the interface, even when returning from a scan.
bool radio(bool station) {
  if (radioStarted) {
    if (esp_wifi_stop() != ESP_OK)
      return false;
    radioStarted = false;
  }
  if (esp_wifi_set_mode(station ? WIFI_MODE_STA : WIFI_MODE_AP) != ESP_OK)
    return false;
  if (!station && esp_wifi_set_config(WIFI_IF_AP, &accessPoint) != ESP_OK)
    return false;
  radioStarted = esp_wifi_start() == ESP_OK;
  if (radioStarted)
    ESP_LOGI("MSO", "Wi-Fi mode: %s", station ? "station only" : "AP only");
  return radioStarted;
}
int64_t retry, deadline;
constexpr int64_t second = 1000000;

bool onAP(httpd_req_t *r) {
  wifi_mode_t mode;
  if (esp_wifi_get_mode(&mode) != ESP_OK || mode != WIFI_MODE_AP)
    return false;
  int fd = httpd_req_to_sockfd(r);
  auto ipv4 = [](sockaddr_storage &s) -> uint32_t {
    if (s.ss_family == AF_INET)
      return ntohl(reinterpret_cast<sockaddr_in *>(&s)->sin_addr.s_addr);
    auto &ip = reinterpret_cast<sockaddr_in6 *>(&s)->sin6_addr;
    constexpr uint8_t mapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 255, 255};
    if (s.ss_family != AF_INET6 || memcmp(ip.s6_addr, mapped, 12))
      return 0;
    uint32_t addr;
    memcpy(&addr, ip.s6_addr + 12, 4);
    return ntohl(addr);
  };
  sockaddr_storage local{}, peer{};
  socklen_t n = sizeof local, m = sizeof peer;
  return !getsockname(fd, (sockaddr *)&local, &n) &&
         !getpeername(fd, (sockaddr *)&peer, &m) && ipv4(local) == 0xc0a80401 &&
         (ipv4(peer) >> 8) == 0xc0a804;
}
using Handler = esp_err_t (*)(httpd_req_t *);
bool authorized(const char *value) {
  std::lock_guard guard(lock);
  return auth[0] && !strcmp(value, auth);
}
esp_err_t dispatch(httpd_req_t *r) {
  if (!onAP(r)) {
    char supplied[sizeof auth] = {};
    if (httpd_req_get_hdr_value_str(r, "Authorization", supplied,
                                    sizeof supplied) != ESP_OK ||
        !authorized(supplied)) {
      httpd_resp_set_status(r, "401 Unauthorized");
      httpd_resp_set_hdr(r, "WWW-Authenticate", "Basic realm=\"ESP-MSO LAN\"");
      return httpd_resp_sendstr(
          r, "Tap Settings on the touchscreen for the LAN login.");
    }
  }
  return (*static_cast<Handler *>(r->user_ctx))(r);
}
void event(void *, esp_event_base_t base, int32_t id, void *data) {
  std::lock_guard guard(lock);
  // Ignore late events from an intentionally disconnected station.
  if (!useClient || (!deadline && !online))
    return;
  if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    auto &ip = static_cast<ip_event_got_ip_t *>(data)->ip_info;
    snprintf(state, sizeof state, "http://" IPSTR, IP2STR(&ip.ip));
    ESP_LOGI("MSO", "Wi-Fi client got DHCP address %s", state);
    online = true;
    deadline = 0;
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
    strcpy(state, "Waiting for DHCP");
  } else if ((base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) ||
             (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP)) {
    online = false;
    strcpy(state, "Offline - check network and password. Retrying");
    deadline = 0;
    retry = esp_timer_get_time() + 15 * second;
  }
}
// Only this task changes the station. Never block the instrument or HTTP loop.
void worker(void *) {
  unsigned applied = 0;
  for (;;) {
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
    std::unique_lock guard(lock);
    if (applied != revision) {
      auto target = revision;
      bool station = useClient;
      online = false;
      deadline = 0;
      guard.unlock();
      // Let a portal save finish its response before taking down the AP.
      vTaskDelay(pdMS_TO_TICKS(350));
      bool ok = radio(station);
      guard.lock();
      if (target != revision)
        continue;
      if (!ok) {
        strcpy(state, "Wi-Fi start failed. Retrying");
        continue;
      }
      applied = target;
      retry = 0;
      strcpy(state, station ? "Connecting..." : "Access point only");
    }
    if (scan.busy) {
      bool restoreAP = !useClient;
      auto target = revision;
      bool connecting = deadline != 0;
      if (connecting)
        deadline = 0;
      guard.unlock();
      if (connecting)
        esp_wifi_disconnect();
      if (!restoreAP || radio(true))
        scan_networks();
      else {
        std::lock_guard update(lock);
        scan.busy = false;
        scan.failed = true;
      }
      guard.lock();
      if (restoreAP && revision == target) {
        guard.unlock();
        bool ok = radio(false);
        guard.lock();
        if (!ok)
          ++revision;
      }
      continue;
    }
    if (!useClient || online)
      continue;
    auto now = esp_timer_get_time();
    if (deadline) {
      if (now < deadline)
        continue;
      deadline = 0;
      retry = now + 15 * second;
      strcpy(state, "Connection timeout - retrying");
      guard.unlock();
      esp_wifi_disconnect();
      continue;
    }
    if (now < retry)
      continue;
    wifi_config_t cfg{};
    memcpy(cfg.sta.ssid, saved.ssid, sizeof cfg.sta.ssid);
    memcpy(cfg.sta.password, saved.key, sizeof cfg.sta.password);
    cfg.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    cfg.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    cfg.sta.pmf_cfg.capable = true;
    strcpy(state, "Connecting...");
    deadline = now + 30 * second;
    guard.unlock();
    if (esp_wifi_set_config(WIFI_IF_STA, &cfg) != ESP_OK ||
        esp_wifi_connect() != ESP_OK) {
      guard.lock();
      if (applied == revision) {
        strcpy(state, "Wi-Fi unavailable - retrying");
        deadline = 0;
        retry = now + 15 * second;
      }
    }
  }
}
esp_err_t configure(httpd_req_t *r) {
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  if (!onAP(r)) {
    httpd_resp_set_status(r, "403 Forbidden");
    return httpd_resp_sendstr(r,
                              "Join ESP-MSO Wi-Fi to change network settings.");
  }
  if (!httpd_req_get_hdr_value_len(r, "X-MSO-Control") || !r->content_len ||
      r->content_len > 96)
    return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST,
                               "Invalid network request");
  char payload[96];
  for (size_t pos = 0; pos < r->content_len;) {
    int n = httpd_req_recv(r, payload + pos, r->content_len - pos);
    if (n <= 0)
      return ESP_FAIL;
    pos += n;
  }
  WifiProfile profile{};
  if (!parseProfile(payload, r->content_len, profile))
    return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST,
                               "Check SSID and password length.");
  if (!save_client(profile))
    return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR,
                               "Could not save Wi-Fi settings");
  return httpd_resp_sendstr(r, "OK");
}
} // namespace

void request_scan() {
  std::lock_guard guard(lock);
  if (scan.busy)
    return;
  scan = {};
  scan.busy = true;
  xTaskNotifyGive(clientTask);
}
void read_scan(WifiScan &result) {
  std::lock_guard guard(lock);
  result = scan;
}
// Store mode independently so going back to AP retains the saved client.
static bool persist(bool client, const WifiProfile &profile,
                    bool changeProfile) {
  if ((client || profile.ssid[0]) && !profile.valid())
    return false;
  nvs_handle_t store;
  auto err = nvs_open("network", NVS_READWRITE, &store);
  if (err == ESP_OK) {
    if (changeProfile)
      err = profile.ssid[0]
                ? nvs_set_blob(store, "client", &profile, sizeof profile)
                : nvs_erase_key(store, "client");
    if (err == ESP_ERR_NVS_NOT_FOUND)
      err = ESP_OK;
    if (err == ESP_OK)
      err = nvs_set_u8(store, "station", client);
    if (err == ESP_OK)
      err = nvs_commit(store);
    nvs_close(store);
  }
  if (err != ESP_OK)
    return false;
  {
    saved = profile;
    useClient = client;
    online = false;
    deadline = 0;
    strcpy(state, client ? "Connecting..." : "Starting access point...");
    ++revision;
  }
  xTaskNotifyGive(clientTask);
  return true;
}

bool save_client(const WifiProfile &profile) {
  std::lock_guard guard(lock);
  return persist(profile.ssid[0], profile, true);
}
bool select_client(bool client) {
  std::lock_guard guard(lock);
  return persist(client, saved, false);
}
static bool install_login(const char *value, bool persistKey) {
  if (!validLogin(value))
    return false;
  char plain[40], next[64] = "Basic ";
  snprintf(plain, sizeof plain, "scope:%s", value);
  size_t n;
  if (mbedtls_base64_encode((unsigned char *)next + 6, sizeof next - 6, &n,
                            (unsigned char *)plain, strlen(plain)))
    return false;
  if (persistKey) {
    nvs_handle_t store;
    if (nvs_open("network", NVS_READWRITE, &store) != ESP_OK)
      return false;
    bool ok = nvs_set_str(store, "lan_key", value) == ESP_OK &&
              nvs_commit(store) == ESP_OK;
    nvs_close(store);
    if (!ok)
      return false;
  }
  std::lock_guard guard(lock);
  strcpy(login, value);
  strcpy(auth, next);
  return true;
}
bool save_login(const char *value) { return install_login(value, true); }
void client_start(const wifi_config_t &ap) {
  accessPoint = ap;
  uint8_t preferred = 0;
  nvs_handle_t store;
  char initial[33]{};
  auto result = nvs_open("network", NVS_READONLY, &store);
  if (result == ESP_OK) {
    size_t length = sizeof initial;
    result = nvs_get_str(store, "lan_key", initial, &length);
    size_t size = sizeof saved;
    if (nvs_get_blob(store, "client", &saved, &size) != ESP_OK ||
        size != sizeof saved || !saved.valid())
      saved = {};
    nvs_get_u8(store, "station", &preferred);
    nvs_close(store);
  }
  useClient = preferred == 1 && saved.valid();
  ESP_ERROR_CHECK(radio(useClient) ? ESP_OK : ESP_FAIL);
  if (useClient) {
    strcpy(state, "Connecting...");
  }

  if (result == ESP_ERR_NVS_NOT_FOUND) {
    esp_fill_random(initial, 12);
    for (int i = 0; i < 12; i++)
      initial[i] = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ"[uint8_t(initial[i]) & 31];
    if (save_login(initial))
      ESP_LOGI("MSO", "LAN login initialized");
  } else if (result == ESP_OK && install_login(initial, false)) {
    ESP_LOGI("MSO", "LAN login restored");
  }
  if (!login[0])
    ESP_LOGE("MSO", "LAN access locked. Set LAN login in Settings.");
  ESP_ERROR_CHECK(
      esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, event, nullptr));
  ESP_ERROR_CHECK(
      esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, event, nullptr));
  ESP_ERROR_CHECK(xTaskCreate(worker, "wifi-client", 6144, nullptr, 3,
                              &clientTask) == pdPASS
                      ? ESP_OK
                      : ESP_ERR_NO_MEM);
}
void client_status(char (&status)[64], char (&key)[33], bool &client,
                   char (&ssid)[33]) {
  std::lock_guard guard(lock);
  strcpy(status, state);
  strcpy(key, login);
  client = useClient;
  strcpy(ssid, saved.ssid);
}
void client_header(httpd_req_t *r, char (&status)[64]) {
  {
    std::lock_guard guard(lock);
    strcpy(status, state);
  }
  httpd_resp_set_hdr(r, "X-WiFi", status);
  if (onAP(r))
    httpd_resp_set_hdr(r, "X-WiFi-Setup", "1");
}
void add_route(httpd_handle_t server, httpd_uri_t uri) {
  static Handler handlers[12];
  static size_t count = 0;
  ESP_ERROR_CHECK(count < 12 ? ESP_OK : ESP_ERR_NO_MEM);
  handlers[count] = uri.handler;
  uri.user_ctx = &handlers[count++];
  uri.handler = dispatch;
  ESP_ERROR_CHECK(httpd_register_uri_handler(server, &uri));
}
void client_routes(httpd_handle_t server) {
  httpd_uri_t uri{};
  uri.uri = "/wifi";
  uri.method = HTTP_POST;
  uri.handler = configure;
  add_route(server, uri);
}
