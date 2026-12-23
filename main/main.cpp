#include "bootloader_random.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "fixture.hpp"
#include "network.hpp"
#include "nvs.h"
#include "nvs_flash.h"
#include "peripherals.hpp"
#include <cstdio>
#include <cstring>
#include <mutex>

#ifdef CONFIG_MSO_DEMO
constexpr bool simulated = true;
#else
constexpr bool simulated = false;
#endif
static std::mutex guard;
static Settings requested;
static Battery battery;
#include "panel.hpp"
static Run run = Running;
static unsigned request_id, active_id;
static int64_t expires;
static Stimulus pending, stimulus;
static Calibration device;
static bool attached;
static bool expired() {
  return requested.output && esp_timer_get_time() >= expires;
}
static bool drive_allowed(const Settings &s, bool connected) {
  return !simulated && connected && !fixture_code() && s.family == 5 &&
         !s.offset && !s.ac && s.probe == 10 &&
         s.rate <= (s.output == Pattern ? 13 : 10) && s.position >= 0 &&
         (s.output == Pattern || s.source == Edge);
}
static TaskHandle_t panel_task;
static Frame current, last;
static const char *state = "WAIT USB";
static const char *progress = "";
void scope_progress(int status) {
  const char *names[] = {
      "",          "Standby",        "", "Pre-trigger", "Waiting for trigger",
      "Triggered", "Reading samples"};
  std::lock_guard lock(guard);
  if (active_id == request_id)
    progress = names[status];
}
static bool valid;
// All output changes are serialized through the capture task. Acquisition
// edits inherit OUT without restarting its safety deadline.
static bool bnc_locked(bool on) {
  if (on &&
      (simulated || !attached || fixture_code() || requested.output != Passive))
    return false;
  if (!on && requested.output != Bnc)
    return true;
  requested.output = on ? Bnc : Passive;
  if (on)
    expires = esp_timer_get_time() + 180000000;
  ++request_id;
  return true;
}
static void stop_locked(bool all) {
  ++request_id;
  run = Stopped;
  if (all || requested.output != Bnc)
    requested.output = Passive;
  if (!valid)
    state = "STOPPED";
}
static void arm_locked(Settings s, Run action) {
  if (requested.output == Bnc && !s.output)
    s.output = Bnc;
  progress = "Applying";
  requested = s;
  run = action;
  valid = false;
  state = "ARMING";
  ++request_id;
  if (s.output && s.output != Bnc)
    expires = esp_timer_get_time() + 180000000;
}
static unsigned sequence;
static char password[13];
extern const char page[] asm("_binary_index_html_start");

bool settings_changed() {
  std::lock_guard lock(guard);
  return run == Stopped || request_id != active_id || expired();
}
static void publish(const char *label, bool captured = false) {
  {
    std::lock_guard lock(guard);
    if ((captured || !strcmp(label, "NO TRIGGER") ||
         !strcmp(label, "LEVEL RANGE")) &&
        active_id != request_id)
      return;
    if (captured && run == Stopped)
      return;
    if (captured && run == Single) {
      run = Stopped;
      if (requested.output != Bnc)
        requested.output = Passive;
    }
    state = label;
    valid = captured;
    if (valid) {
      last = current;
      sequence++;
    }
  }
  if (captured && (sequence == 1 || sequence % 25 == 0)) {
    ESP_LOGI("MSO", "Capture %u: %u bytes, %s, first count %d, logic %02x",
             sequence, unsigned(sizeof current.raw), label, current.count(0),
             current.logic(0));
  }
  if (panel_task)
    xTaskNotifyGive(panel_task);
}
void publish_pattern_frame() {
  publish(current.forced ? "FORCED" : "TRIGGERED", true);
}
// A single task owns I2C. Long trigger waits never stall battery updates.
static void peripherals(void *) {
  static Frame snapshot;
  int64_t next = 0;
  Battery sample;
  for (;;) {
    if (esp_timer_get_time() >= next) {
      sample = read_battery();
      next = esp_timer_get_time() + 1000000;
    }
#ifdef CONFIG_MSO_WAVESHARE
    View v;
    {
      std::lock_guard lock(guard);
      battery = sample;
      if (valid)
        snapshot = last;
      v = {requested, device,
           run,       state,
           progress,  password,
           battery,   request_id,
           sequence,  valid ? &snapshot : nullptr,
           false,     attached && !simulated};
    }
    v.batteryEnabled = battery_enabled();
    client_status(v.wifi, v.login, v.client, v.ssid);
    v.profile = device_correction(v.cal.serial, v.settings.probe);
    Panel::Action action = Panel::None;
    if (panel_poll(v, action)) {
      std::lock_guard lock(guard);
      if (action == Panel::Halt)
        stop_locked(false);
      else if (action == Panel::StopBnc)
        bnc_locked(false);
      else if (request_id == v.revision) {
        if (action == Panel::StartBnc)
          bnc_locked(true);
        else if (action == Panel::Apply && trigger(v.settings, device) >= 0)
          arm_locked(v.settings, v.run);
      }
    }
    if (v.batteryEnabled != battery_enabled()) {
      next = 0;
      sample = {};
    }
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(12));
#else
    const char *label;
    bool captured;
    {
      std::lock_guard lock(guard);
      battery = sample;
      label = state;
      captured = valid;
      if (captured)
        snapshot = last;
    }
    display(label, password, captured ? &snapshot : nullptr, sample);
    int64_t remaining = next - esp_timer_get_time();
    if (remaining > 0)
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(remaining / 1000 + 1));
#endif
  }
}
static void start_peripherals() {
  i2c_master_bus_config_t cfg = {};
  cfg.i2c_port = I2C_NUM_0;
  cfg.sda_io_num = gpio_num_t(CONFIG_MSO_SDA);
  cfg.scl_io_num = gpio_num_t(CONFIG_MSO_SCL);
  cfg.clk_source = I2C_CLK_SRC_DEFAULT;
  cfg.glitch_ignore_cnt = 7;
  cfg.flags.enable_internal_pullup = true;
  i2c_master_bus_handle_t bus;
  if (i2c_new_master_bus(&cfg, &bus) != ESP_OK) {
    ESP_LOGW("i2c", "Display and fuel gauge unavailable");
    return;
  }
  gauge_init(bus);
  display_init(bus);
  if (xTaskCreate(peripherals, "peripherals", 8192, nullptr, 2, &panel_task) !=
      pdPASS)
    ESP_LOGW("i2c", "Peripheral task unavailable");
}
static esp_err_t read_frame(httpd_req_t *r) {
  static Frame copy;
  char header[128], reading[24], extra[240], generator[80];
  const char *stage;
  bool available;
  {
    std::lock_guard lock(guard);
    if (battery_enabled())
      battery.format(reading);
    else
      strcpy(reading, "off");
    const bool playing = requested.output == Pattern;
    snprintf(
        generator, sizeof generator, "%d,%d,%d,%lld", attached && !simulated,
        playing ? pending.mask : 0, playing && pending.continuous,
        playing ? (long long)std::max<int64_t>(
                      0, (expires - esp_timer_get_time() + 999999) / 1000000)
                : 0LL);
    stage = run == Stopped ? "Idle" : progress;
    available = valid;
    if (valid)
      copy = last;
    auto s = valid ? copy.settings : requested;
    snprintf(extra, sizeof extra,
             "%d,%d,%d,%d,%d,%d,%d,%u,%u,%d,%.9f,%s,%d,%d,%u,%d", s.source,
             s.position, s.width, s.family, s.ac, s.offset, s.mode,
             unsigned(s.word), unsigned(s.mask), s.output,
             valid ? copy.shift : 0.0, valid ? copy.serial : device.serial,
             int(run), fixture_code(), request_id, requested.output);
    snprintf(header, sizeof header, "%s,%u,%d,%d,%d,%d,%d,%.9f,%d", state,
             sequence, s.rate, s.probe, s.mv, s.falling, s.automatic,
             copy.scale, div_us_half(s.rate));
  }
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
#ifdef CONFIG_MSO_WAVESHARE
  char wifi[64];
  client_header(r, wifi);
  httpd_resp_set_hdr(r, "X-Panel", "LCD7");
#endif
  httpd_resp_set_hdr(r, "X-Generator", generator);
  httpd_resp_set_hdr(r, "X-MSO", header);
  httpd_resp_set_hdr(r, "X-Progress", stage);
  httpd_resp_set_hdr(r, "X-Inputs", extra);
  httpd_resp_set_hdr(r, "X-Battery", reading);
  httpd_resp_set_type(r, "application/octet-stream");
  return httpd_resp_send(r, (char *)copy.raw, available ? sizeof copy.raw : 0);
}
static esp_err_t configure(httpd_req_t *r) {
  static uint8_t b[1054];
  size_t size = r->content_len;
  auto bad = [&](const char *msg) {
    return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, msg);
  };
  if (!httpd_req_get_hdr_value_len(r, "X-MSO-Control") ||
      (size != 1 && size != 2 && size != 6 && size != 25 && size != sizeof b))
    return bad("Bad control packet");
  for (size_t n = 0; n < size;) {
    int got = httpd_req_recv(r, (char *)b + n, size - n);
    if (got <= 0)
      return ESP_FAIL;
    n += got;
  }
  auto u16 = [](int i) { return b[i] | (b[i + 1] << 8); };
  auto u32 = [&](int i) {
    return unsigned(u16(i)) | (unsigned(u16(i + 2)) << 16);
  };
  if (size == 1) {
    // 0 retains the legacy emergency stop. 1 stops capture only.
    if (b[0] > 3)
      return bad("Unknown command");
    if (b[0] == 3 && !httpd_req_get_hdr_value_len(r, "X-MSO-Drive"))
      return bad("Confirm isolated OUT first");
    if (!b[0])
      fixture_set(0);
    bool ok = true;
    {
      std::lock_guard lock(guard);
      if (b[0] <= 1)
        stop_locked(!b[0]);
      else
        ok = bnc_locked(b[0] == 3);
    }
    return ok ? httpd_resp_sendstr(r, "OK")
              : bad("Check connection and stop other outputs first");
  }
  if (size == 2) {
    int value = u16(0);
    bool blocked;
    {
      std::lock_guard lock(guard);
      blocked = requested.output != Passive;
    }
    if ((value && (blocked || simulated ||
                   !httpd_req_get_hdr_value_len(r, "X-MSO-Drive"))) ||
        !fixture_set(value))
      return bad("Stop other outputs first or check GPIO4");
    return httpd_resp_sendstr(r, "OK");
  }
  Settings s{b[0], b[1], int16_t(u16(2)), b[4], b[5]};
  Run action = Running;
  if (size >= 25) {
    s.source = b[6];
    s.position = int16_t(u16(7));
    s.width = b[9];
    s.family = b[10];
    s.ac = b[11];
    s.offset = int16_t(u16(12));
    s.mode = b[14];
    s.word = u32(15);
    s.mask = u32(19);
    s.output = b[23];
    if (b[24] != Running && b[24] != Single)
      return bad("Select Run or Single");
    action = Run(b[24]);
  }
  Calibration cal;
  bool connected;
  {
    std::lock_guard lock(guard);
    cal = device;
    connected = attached;
  }
  if (trigger(s, cal) < 0)
    return bad("Check level, position, pattern or offset against ADC range");
  if (s.output == Bnc)
    return bad("Reload the viewer to start independent OUT");
  if (s.output && !httpd_req_get_hdr_value_len(r, "X-MSO-Drive"))
    return bad("Explicit test drive required");
  if (s.output && !drive_allowed(s, connected))
    return bad("Check scope connection, output settings and edge trigger");
  if ((size == sizeof b) != (s.output == Pattern))
    return bad("Missing or unexpected pattern");
  bool manual = httpd_req_get_hdr_value_len(r, "X-MSO-Playback") != 0;
  if (manual && (s.output != Pattern || s.source != Edge || !s.automatic ||
                 b[29] == 138 || (action == Running && b[27] != 1)))
    return bad("Invalid manual playback settings");
  if (s.output == Pattern &&
      ((!manual && action != Single) || u16(25) < 2 || u16(25) > 1000 ||
       !b[27] || b[27] > 127 || !b[28] ||
       (b[29] != 10 && b[29] != 7 && b[29] != 4 && b[29] != 138)))
    return bad("Invalid test pattern");
  {
    std::unique_lock lock(guard);
    if (s.output && requested.output == Bnc) {
      lock.unlock();
      return bad("Stop OUT before using the pattern generator");
    }
    if (s.output == Pattern) {
      pending.manual = manual;
      pending.continuous = action == Running;
      pending.length = u16(25);
      pending.loops = b[27];
      pending.mask = b[28];
      pending.clock = b[29] & 127;
      pending.idleTail = b[29] & 128;
      if (manual) {
        for (int i = 0; i < 1024; i++)
          pending.words[i] = b[30 + i % pending.length] & pending.mask;
      } else
        memcpy(pending.words, b + 30, 1024);
    }
    arm_locked(s, action);
  }
  return httpd_resp_sendstr(r, "OK");
}
// Persist only the per-board AP key. The Wi-Fi driver keeps its config in RAM.
static void load_password() {
  nvs_handle_t store;
  ESP_ERROR_CHECK(nvs_open("esp_mso", NVS_READWRITE, &store));
  size_t length = sizeof password;
  auto err = nvs_get_str(store, "ap_key", password, &length);
  if (err == ESP_ERR_NVS_NOT_FOUND) {
    // Generate the key before Wi-Fi starts, using the hardware entropy source.
    bootloader_random_enable();
    esp_fill_random(password, 12);
    bootloader_random_disable();
    for (int i = 0; i < 12; i++)
      password[i] =
          "23456789ABCDEFGHJKLMNPQRSTUVWXYZ"[uint8_t(password[i]) & 31];
    password[sizeof password - 1] = 0;
    ESP_ERROR_CHECK(nvs_set_str(store, "ap_key", password));
    ESP_ERROR_CHECK(nvs_commit(store));
  } else {
    ESP_ERROR_CHECK(err);
    ESP_ERROR_CHECK(length == sizeof password ? ESP_OK : ESP_ERR_INVALID_SIZE);
  }
  nvs_close(store);
}

static void network() {
  ESP_ERROR_CHECK(nvs_flash_init());
  load_password();
  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
  esp_netif_create_default_wifi_ap();
  wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&init));
  ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
#ifdef CONFIG_MSO_WAVESHARE
  esp_netif_create_default_wifi_sta();
#endif
  wifi_config_t cfg = {};
  strcpy((char *)cfg.ap.ssid, "ESP-MSO");
  strcpy((char *)cfg.ap.password, password);
  cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
  cfg.ap.max_connection = 3;
  cfg.ap.channel = 6;
#ifdef CONFIG_MSO_WAVESHARE
  client_start(cfg);
#else
  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
  ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &cfg));
  ESP_ERROR_CHECK(esp_wifi_start());
  ESP_LOGI("MSO", "ESP-MSO key %s   http://192.168.4.1", password);
#endif
  httpd_handle_t server;
  httpd_config_t conf = HTTPD_DEFAULT_CONFIG();
  conf.max_uri_handlers = 12;
  conf.max_resp_headers = 12;
  conf.lru_purge_enable = true;
  conf.stack_size = 8192;
  ESP_ERROR_CHECK(httpd_start(&server, &conf));
  httpd_uri_t root = {};
  root.uri = "/";
  root.method = HTTP_GET;
  root.handler = [](httpd_req_t *r) {
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_sendstr(r, page);
  };
  add_route(server, root);
  root.uri = "/generator.js";
  root.handler = [](httpd_req_t *r) {
    extern const char js[] asm("_binary_generator_js_start");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    httpd_resp_set_type(r, "application/javascript");
    return httpd_resp_sendstr(r, js);
  };
  add_route(server, root);
  root.uri = "/library.js";
  root.handler = [](httpd_req_t *r) {
    extern const char library[] asm("_binary_library_js_start");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    httpd_resp_set_type(r, "application/javascript");
    return httpd_resp_sendstr(r, library);
  };
  add_route(server, root);
  extern void storage_routes(httpd_handle_t);
  storage_routes(server);
#ifdef CONFIG_MSO_WAVESHARE
  client_routes(server);
#endif
  root.uri = "/frame";
  root.handler = read_frame;
  add_route(server, root);
  root.uri = "/settings";
  root.method = HTTP_POST;
  root.handler = configure;
  add_route(server, root);
}
extern "C" void app_main() {
  network();
  start_peripherals();
  if (!simulated)
    usb_start();
  Scope scope{transport(), {}};
  bool ready = false;
  for (;;) {
    if (!simulated && !ready) {
      publish("WAIT USB");
      if (!connect_scope(scope.cal)) {
        scope.link.sleep(500);
        continue;
      }
      publish("SETTLING");
      if (!scope.reset()) {
        disconnect_scope();
        publish("USB ERROR");
        scope.link.sleep(1000);
        continue;
      }
      ESP_LOGI("MSO", "Scope reset and status OK");
      {
        std::lock_guard lock(guard);
        device = scope.cal;
        attached = true;
      }
      ready = true;
    }
    bool idle, wantBnc;
    {
      std::lock_guard lock(guard);
      if (expired()) {
        if (requested.output == Bnc)
          bnc_locked(false);
        else {
          stop_locked(true);
          state = "OUTPUT OFF";
        }
      }
      idle = run == Stopped;
      wantBnc = requested.output == Bnc;
      active_id = request_id;
      if (run != Stopped) {
        current.settings = requested;
        if (requested.output == Pattern)
          stimulus = pending;
      }
    }
    Result result = OK;
    if (scope.bncActive != wantBnc && !scope.set_bnc(wantBnc))
      result = IO_ERROR;
    if (result == OK && (idle || settings_changed())) {
      scope.link.sleep(40);
      continue;
    }
    if (result == OK) {
      if (simulated) {
        demo(current);
        scope.link.sleep(100);
      } else
        result = scope.capture(
            current, current.settings.output == Pattern ? &stimulus : nullptr);
    }
    if (result != OK && result != CANCEL)
      ESP_LOGW("MSO", "Capture result %d", int(result));
    if (result != OK && result != CANCEL) {
      std::lock_guard lock(guard);
      if (result == IO_ERROR) {
        attached = false;
        if (requested.output) {
          requested.output = Passive;
          ++request_id;
        }
      }
      if (active_id == request_id &&
          (run == Single || (requested.output && requested.output != Bnc))) {
        run = Stopped;
        if (requested.output != Bnc)
          requested.output = Passive;
      }
    }
    if (result == IO_ERROR) {
      if (scope.bncActive)
        scope.set_bnc(false);
      fixture_set(0);
      disconnect_scope();
      ready = false;
      publish("USB ERROR");
      scope.link.sleep(1000);
    } else if (result == RANGE) {
      publish("LEVEL RANGE");
      scope.link.sleep(300);
    } else if (result == TIMEOUT)
      publish("NO TRIGGER");
    else if (result == OK && !settings_changed())
      publish(simulated        ? "DEMO"
              : current.forced ? "FORCED"
                               : "TRIGGERED",
              true);
  }
}
