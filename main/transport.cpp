#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "scope.hpp"
#include "soc/usb_dwc_struct.h"
#include "usb/usb_helpers.h"
#include "usb/usb_host.h"
#include <algorithm>
#include <cstring>

// All client events and transfers run on the acquisition task. Only one
// transaction is outstanding, including during disconnect and cancellation.
static usb_host_client_handle_t client;
static usb_device_handle_t dev;
static usb_transfer_t *xfer;
static bool done, gone, claimed;
static uint8_t in_ep, out_ep;
static int mps;

static void daemon_task(void *) {
  for (;;) {
    uint32_t flags;
    ESP_ERROR_CHECK(usb_host_lib_handle_events(portMAX_DELAY, &flags));
  }
}
void usb_start() {
  usb_host_config_t host = {};
  host.intr_flags = ESP_INTR_FLAG_LEVEL1;
  ESP_ERROR_CHECK(usb_host_install(&host));
  if (xTaskCreate(daemon_task, "usb", 4096, nullptr, 6, nullptr) != pdPASS)
    abort();
  usb_host_client_config_t cfg = {};
  cfg.max_num_event_msg = 8;
  cfg.async.client_event_callback = [](const usb_host_client_event_msg_t *e,
                                       void *) {
    if (e->event == USB_HOST_CLIENT_EVENT_DEV_GONE &&
        e->dev_gone.dev_hdl == dev)
      gone = true;
  };
  ESP_ERROR_CHECK(usb_host_client_register(&cfg, &client));
  ESP_ERROR_CHECK(usb_host_transfer_alloc(4160, 0, &xfer));
  xfer->callback = [](usb_transfer_t *) { done = true; };
}
static int transfer(uint8_t ep, int len) {
  if (gone)
    return -1;
  done = false;
  xfer->device_handle = dev;
  xfer->bEndpointAddress = ep;
  xfer->num_bytes = len;
  auto err = ep ? usb_host_transfer_submit(xfer)
                : usb_host_transfer_submit_control(client, xfer);
  if (err != ESP_OK) {
    ESP_LOGE("usb", "submit ep=%02x: %s", ep, esp_err_to_name(err));
    return -1;
  }
  auto start = esp_timer_get_time();
  bool cancelled = false;
  while (!done) {
    usb_host_client_handle_events(client, pdMS_TO_TICKS(10));
    auto age = esp_timer_get_time() - start;
    if (!done && ep && !cancelled && age > 1000000) {
      usb_host_endpoint_halt(dev, ep);
      usb_host_endpoint_flush(dev, ep);
      cancelled = true;
    }
    // Never reuse a transfer that the USB controller still owns.
    if (!done && age > 3000000) {
      ESP_LOGE("usb", "Controller did not return transfer");
      esp_restart();
    }
  }
  if (gone || cancelled || xfer->status != USB_TRANSFER_STATUS_COMPLETED) {
    ESP_LOGE("usb", "ep=%02x status=%d cancelled=%d", ep, int(xfer->status),
             cancelled);
    return -1;
  }
  return xfer->actual_num_bytes;
}
static bool control(uint8_t req, uint16_t val) {
  uint8_t setup[] = {0x41, req, uint8_t(val), uint8_t(val >> 8), 0, 0, 0, 0};
  memcpy(xfer->data_buffer, setup, 8);
  if (transfer(0, 8) >= 0)
    return true;
  ESP_LOGE("usb", "CP210x request %02x failed", req);
  return false;
}
void scope_progress(int);
void publish_pattern_frame();
struct UsbLink : Link {
  void pattern_frame() override { publish_pattern_frame(); }
  void progress(int status) override { scope_progress(status); }
  int64_t ms() override { return esp_timer_get_time() / 1000; }
  void sleep(int n) override { vTaskDelay(pdMS_TO_TICKS(n)); }
  bool changed() override { return settings_changed(); }
  bool exchange(const uint8_t *data, int len, uint8_t *reply, int n) override {
    if (len < 1 || len > 4160)
      return false;
    memcpy(xfer->data_buffer, data, len);
    if (transfer(out_ep, len) != len)
      return false;
    auto end = ms() + 1000;
    while (n) {
      int got = transfer(in_ep, ((n + mps - 1) / mps) * mps);
      if (got < 0 || got > n || ms() > end)
        return false;
      memcpy(reply, xfer->data_buffer, got);
      reply += got;
      n -= got;
    }
    return true;
  }
};
Link &transport() {
  static UsbLink link;
  return link;
}
void disconnect_scope() {
  if (!dev)
    return;
  if (claimed) {
    usb_host_interface_release(client, dev, 0);
    claimed = false;
  }
  usb_host_device_close(client, dev);
  dev = nullptr;
}
static bool open_device(uint8_t addr, Calibration &cal) {
  gone = false;
  if (usb_host_device_open(client, addr, &dev) != ESP_OK)
    return false;
  const usb_device_desc_t *d;
  if (usb_host_get_device_descriptor(dev, &d) != ESP_OK)
    return false;
  ESP_LOGI("usb", "Device %04x:%04x", d->idVendor, d->idProduct);
  if (d->idVendor != 0x3195 || d->idProduct != 0xf190)
    return false;
  usb_device_info_t info = {};
  if (usb_host_device_info(dev, &info) != ESP_OK)
    return false;
  auto sn = info.str_desc_serial_num;
  if (!sn || sn->bLength != 40) {
    ESP_LOGE("usb", "Missing calibration serial");
    return false;
  }
  char digits[20] = {};
  for (int i = 0; i < 19; i++) {
    if (sn->wData[i] > 127)
      return false;
    digits[i] = sn->wData[i];
  }
  if (!calibrate(digits, cal))
    return false;
  ESP_LOGI("usb", "MSO-19 serial %s", digits);
  const usb_config_desc_t *cfg;
  if (usb_host_get_active_config_descriptor(dev, &cfg) != ESP_OK)
    return false;
  int offset = 0;
  auto iface = usb_parse_interface_descriptor(cfg, 0, 0, &offset);
  if (!iface)
    return false;
  in_ep = out_ep = 0;
  for (int i = 0; i < iface->bNumEndpoints; i++) {
    int off = offset;
    auto ep = usb_parse_endpoint_descriptor_by_index(iface, i,
                                                     cfg->wTotalLength, &off);
    if (!ep || (ep->bmAttributes & 3) != 2)
      continue;
    if (ep->bEndpointAddress & 128) {
      in_ep = ep->bEndpointAddress;
      mps = ep->wMaxPacketSize;
    } else
      out_ep = ep->bEndpointAddress;
  }
  if (!in_ep || !out_ep || mps <= 0 || mps > 64 || 3072 % mps ||
      usb_host_interface_claim(client, dev, 0, 0) != ESP_OK)
    return false;
  claimed = true;
  // CP210x UART enable, 3.6864 MHz / 8, 8N1, assert DTR/RTS, purge.
  return control(0, 1) && control(1, 8) && control(3, 0x800) &&
         control(7, 0x303) && control(0x12, 0xf);
}
bool connect_scope(Calibration &cal) {
  usb_host_client_handle_events(client, 0);
  uint8_t addr[8];
  int n = 0;
  if (usb_host_device_addr_list_fill(8, addr, &n) != ESP_OK)
    return false;
  // Read the controller only. Its port power flag cannot measure actual VBUS.
  static uint32_t previous = UINT32_MAX;
  static int64_t next = 0;
  usb_dwc_hprt_reg_t port = {};
  port.val = USB_DWC.hprt_reg.val;
  if (n != 1 && (previous != port.val || esp_timer_get_time() >= next)) {
    ESP_LOGI("usb",
             "Waiting, devices=%d connected=%u enabled=%u lines=%u "
             "power_cmd=%u overcurrent=%u",
             n, unsigned(port.prtconnsts), unsigned(port.prtena),
             unsigned(port.prtlnsts), unsigned(port.prtpwr),
             unsigned(port.prtovrcurract));
    previous = port.val;
    next = esp_timer_get_time() + 5000000;
  }
#ifdef CONFIG_MSO_WAVESHARE
  // A warm restart can leave the CP210x connected after a failed descriptor
  // read. Retry only an empty, connected root port, never an open device.
  static unsigned stalled = 0;
  if (!n && port.prtconnsts && port.prtena && !port.prtovrcurract) {
    if (++stalled >= 8) {
      stalled = 0;
      ESP_LOGW("usb", "Retrying USB enumeration");
      if (usb_host_lib_set_root_port_power(false) == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(250));
        ESP_ERROR_CHECK_WITHOUT_ABORT(usb_host_lib_set_root_port_power(true));
      }
    }
  } else
    stalled = 0;
#endif
  if (n != 1)
    return false;
  if (open_device(addr[0], cal))
    return true;
  disconnect_scope();
  return false;
}
