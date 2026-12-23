#include "correction.hpp"
#include "network.hpp"
#include "nvs.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>

namespace {
esp_err_t error(httpd_req_t *r, const char *msg) {
  return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, msg);
}
bool receive(httpd_req_t *r, char *buf, size_t limit) {
  if (!r->content_len || r->content_len > limit)
    return false;
  size_t pos = 0;
  while (pos < r->content_len) {
    int n = httpd_req_recv(r, buf + pos, r->content_len - pos);
    if (n <= 0)
      return false;
    pos += n;
  }
  buf[pos] = 0;
  return strlen(buf) == pos;
}
extern const char defaults[] asm("_binary_profiles_json_start");
esp_err_t profiles(httpd_req_t *r) {
  static char buf[3073];
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  httpd_resp_set_type(r, "application/json");
  nvs_handle_t store;
  if (nvs_open("esp_mso", NVS_READWRITE, &store) != ESP_OK)
    return error(r, "Profile store unavailable");
  size_t n = sizeof buf;
  esp_err_t err;
  if (r->method == HTTP_POST) {
    if (!httpd_req_get_hdr_value_len(r, "X-MSO-Control") ||
        !receive(r, buf, sizeof buf - 1) || !valid_profiles(buf)) {
      nvs_close(store);
      return error(r, "Invalid profiles or over 3072 bytes");
    }

    err = nvs_set_str(store, "profiles", buf);
    if (err == ESP_OK)
      err = nvs_commit(store);
    if (err == ESP_OK)
      profiles_changed();
  } else
    err = nvs_get_str(store, "profiles", buf, &n);
  nvs_close(store);
  if (err == ESP_ERR_NVS_NOT_FOUND)
    return httpd_resp_sendstr(r, defaults);
  if (err != ESP_OK)
    return error(r, "Could not store or read corrections");
  return httpd_resp_sendstr(r, buf);
}
} // namespace
#ifdef CONFIG_MSO_WAVESHARE
#include "driver/sdspi_host.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include <cstdlib>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
bool sd_select(bool enabled);
namespace {
sdmmc_card_t *card;
const char *folder = "/sd/ESP-MSO";
bool mount_card() {
  if (card)
    return true;
  spi_bus_config_t bus = {};
  bus.mosi_io_num = 11;
  bus.miso_io_num = 13;
  bus.sclk_io_num = 12;
  bus.quadwp_io_num = bus.quadhd_io_num = -1;
  if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK)
    return false;
  sdmmc_host_t host = SDSPI_HOST_DEFAULT();
  host.slot = SPI2_HOST;
  host.max_freq_khz = 10000;
  sdspi_device_config_t cfg = SDSPI_DEVICE_CONFIG_DEFAULT();
  cfg.host_id = SPI2_HOST;
  cfg.gpio_cs = SDSPI_SLOT_NO_CS;
  esp_vfs_fat_sdmmc_mount_config_t fs = {};
  fs.max_files = 3;
  // SPI2 is dedicated to the card. EXIO4 stays low until safe eject.
  if (!sd_select(true) ||
      esp_vfs_fat_sdspi_mount("/sd", &host, &cfg, &fs, &card) != ESP_OK) {
    card = nullptr;
    sd_select(false);
    spi_bus_free(SPI2_HOST);
    return false;
  }
  // Reuse an existing library without moving or renaming card files.
  folder = "/sd/ESP-MSO";
  struct stat st{};
  if (stat(folder, &st) != 0 && errno == ENOENT &&
      stat("/sd/SIGROK", &st) == 0 && S_ISDIR(st.st_mode))
    folder = "/sd/SIGROK";
  return true;
}
bool valid_name(const char *s) {
  size_t base = strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-");
  return base >= 1 && base <= 8 &&
         (!strcmp(s + base, ".MSO") || !strcmp(s + base, ".PAT") ||
          !strcmp(s + base, ".CAL"));
}
esp_err_t storage(httpd_req_t *r) {
  char op[16] = {}, name[16] = {}, path[48] = {};
  if (httpd_req_get_hdr_value_str(r, "X-Card", op, sizeof op) != ESP_OK)
    return error(r, "Missing card operation");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  if (!strcmp(op, "mount") && !mount_card())
    return error(r, "Cannot mount card. Insert a FAT32 card and retry.");
  if (!strcmp(op, "eject") && card) {
    if (esp_vfs_fat_sdcard_unmount("/sd", card) != ESP_OK)
      return error(r, "Eject failed");
    card = nullptr;
    sd_select(false);
    spi_bus_free(SPI2_HOST);
  }
  if (!card)
    return httpd_resp_sendstr(r, "unmounted");
  if (!strcmp(op, "list") || !strcmp(op, "mount")) {
    uint64_t total = 0, freeBytes = 0;
    if (esp_vfs_fat_info("/sd", &total, &freeBytes) != ESP_OK)
      return error(r, "Card read failed");
    DIR *dir = opendir(folder);
    if (!dir && errno != ENOENT)
      return error(r, "Cannot read capture folder");
    char row[80];
    snprintf(row, sizeof row, "%llu %llu\n", (unsigned long long)freeBytes,
             (unsigned long long)total);
    esp_err_t status = httpd_resp_sendstr_chunk(r, row);
    if (dir) {
      while (status == ESP_OK) {
        auto entry = readdir(dir);
        if (!entry)
          break;
        if (entry->d_type == DT_DIR || !valid_name(entry->d_name))
          continue;
        snprintf(row, sizeof row, "%.12s\n", entry->d_name);
        status = httpd_resp_sendstr_chunk(r, row);
      }
      closedir(dir);
    }
    return status == ESP_OK ? httpd_resp_sendstr_chunk(r, nullptr) : status;
  }
  if (httpd_req_get_hdr_value_str(r, "X-File", name, sizeof name) != ESP_OK ||
      !valid_name(name))
    return error(r, "Use 1-8 uppercase letters, digits, dash or underscore");
  snprintf(path, sizeof path, "%s/%s", folder, name);
  httpd_resp_set_type(r, "text/plain");
  if (!strcmp(op, "delete")) {
    if (unlink(path))
      return error(r, "Cannot delete file");
  } else if (!strcmp(op, "save")) {
    constexpr size_t max = 32768;
    char *data = (char *)malloc(max + 1);
    if (!data || !receive(r, data, max)) {
      free(data);
      return error(r, "Missing data or file too large");
    }
    if (mkdir(folder, 0775) && errno != EEXIST) {
      free(data);
      return error(r, "Cannot create capture folder");
    }
    // One HTTP task owns all card access. Never truncate an existing file.
    struct stat st;
    if (stat(path, &st) == 0 || errno != ENOENT) {
      free(data);
      return error(r, "Choose a new name or check the card");
    }
    auto fp = fopen(path, "wb");
    if (!fp) {
      free(data);
      return error(r, "Unable to create file");
    }
    bool ok = fwrite(data, 1, r->content_len, fp) == r->content_len;
    free(data);
    if (fclose(fp) || !ok) {
      unlink(path);
      return error(r, "Write failed. Check free space.");
    }
  } else if (!strcmp(op, "read")) {
    struct stat st;
    if (stat(path, &st) || st.st_size < 1 || st.st_size > 32768)
      return error(r, "Missing or oversized file");
    auto fp = fopen(path, "rb");
    if (!fp)
      return error(r, "Read failed");
    char block[1024];
    size_t count;
    esp_err_t status = ESP_OK;
    while ((count = fread(block, 1, sizeof block, fp)) > 0) {
      status = httpd_resp_send_chunk(r, block, count);
      if (status != ESP_OK)
        break;
    }
    if (ferror(fp))
      status = ESP_FAIL;
    fclose(fp);
    return status == ESP_OK ? httpd_resp_send_chunk(r, nullptr, 0) : status;
  } else
    return error(r, "Unknown operation");
  return httpd_resp_sendstr(r, "OK");
}
} // namespace
#endif
void storage_routes(httpd_handle_t server) {
  httpd_uri_t uri = {};
  uri.uri = "/profiles.json";
  uri.method = HTTP_GET;
  uri.handler = profiles;
  add_route(server, uri);
  uri.method = HTTP_POST;
  add_route(server, uri);
#ifdef CONFIG_MSO_WAVESHARE
  uri.uri = "/card";
  uri.handler = storage;
  add_route(server, uri);
#endif
}
