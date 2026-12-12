// UNTESTED on hardware (USB-host build): see docs/hive-bridge.md.
#include "hive_port.h"

#if defined(HIVE_BRIDGE_UART)

#include <Preferences.h>

#include "config.h"

// Chosen on the console page, kept across restarts: the wire (UART), or
// this board's own USB serial with tools/hive_relay.py as the cable.
static bool usb_link = false;

bool hive_link_usb() { return usb_link; }
Stream &hive_port() { return usb_link ? static_cast<Stream &>(Serial) : static_cast<Stream &>(Serial1); }
void hive_port_begin() {
  Preferences p;
  p.begin("hivebridge", true);
  usb_link = p.getString("hivelink", "uart") == "usb";
  p.end();
  Serial1.setRxBufferSize(16384);  // a status reply is a few KB
  Serial1.begin(HIVE_UART_BAUD, SERIAL_8N1, HIVE_UART_RX_PIN, HIVE_UART_TX_PIN);
}

#elif !defined(HIVE_BRIDGE_USB_HOST)

bool hive_link_usb() { return false; }
Stream &hive_port() { return Serial; }
void hive_port_begin() {}

#else

#include <freertos/stream_buffer.h>
#include <usb/usb_host.h>

// A minimal USB host for one CDC serial device: BuzzAirHive (the C3's
// USB-Serial/JTAG) or the Pico. It feeds the same lines the relay does,
// including the "hello" that says which Hive is plugged in.
namespace {

constexpr size_t RX_BUFFER = 16384;  // a status reply is a few KB
constexpr size_t XFER = 512;
constexpr uint16_t ESPRESSIF_VID = 0x303A;

usb_host_client_handle_t client;
usb_device_handle_t device = nullptr;
usb_transfer_t *in_xfer, *out_xfer, *ctrl_xfer;
StreamBufferHandle_t rx;
SemaphoreHandle_t out_free;
volatile bool connected = false;
volatile uint8_t new_address = 0;
volatile bool gone = false;
int claimed = -1;
bool at_line_start = true;
char mac[24] = "";

void in_done(usb_transfer_t *t) {
  if (t->status == USB_TRANSFER_STATUS_COMPLETED && t->actual_num_bytes > 0) {
    xStreamBufferSend(rx, t->data_buffer, t->actual_num_bytes, 0);
    at_line_start = t->data_buffer[t->actual_num_bytes - 1] == '\n';
  }
  if (connected && t->status == USB_TRANSFER_STATUS_COMPLETED)
    usb_host_transfer_submit(t);
}

void out_done(usb_transfer_t *) { xSemaphoreGive(out_free); }
void ctrl_done(usb_transfer_t *) {}

void on_event(const usb_host_client_event_msg_t *msg, void *) {
  if (msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV)
    new_address = msg->new_dev.address;
  else if (msg->event == USB_HOST_CLIENT_EVENT_DEV_GONE)
    gone = true;
}

// The CDC data interface and its two bulk endpoints.
bool claim(const usb_config_desc_t *config) {
  int offset = 0;
  const usb_standard_desc_t *d = reinterpret_cast<const usb_standard_desc_t *>(config);
  while ((d = usb_parse_next_descriptor_of_type(d, config->wTotalLength,
                                                USB_B_DESCRIPTOR_TYPE_INTERFACE, &offset))) {
    const usb_intf_desc_t *intf = reinterpret_cast<const usb_intf_desc_t *>(d);
    if (intf->bInterfaceClass != USB_CLASS_CDC_DATA) continue;
    uint8_t in = 0, out = 0;
    uint16_t packet = 64;
    for (int i = 0; i < intf->bNumEndpoints; i++) {
      int at = offset;
      const usb_ep_desc_t *ep =
          usb_parse_endpoint_descriptor_by_index(intf, i, config->wTotalLength, &at);
      if (!ep || USB_EP_DESC_GET_XFERTYPE(ep) != USB_TRANSFER_TYPE_BULK) continue;
      if (USB_EP_DESC_GET_EP_DIR(ep)) {
        in = ep->bEndpointAddress;
        packet = USB_EP_DESC_GET_MPS(ep);
      } else {
        out = ep->bEndpointAddress;
      }
    }
    if (!in || !out) continue;
    if (usb_host_interface_claim(client, device, intf->bInterfaceNumber,
                                 intf->bAlternateSetting) != ESP_OK)
      return false;
    claimed = intf->bInterfaceNumber;
    in_xfer->device_handle = out_xfer->device_handle = device;
    in_xfer->bEndpointAddress = in;
    in_xfer->num_bytes = XFER - XFER % packet;
    out_xfer->bEndpointAddress = out;
    return true;
  }
  return false;
}

void attach(uint8_t address) {
  if (device || usb_host_device_open(client, address, &device) != ESP_OK) return;
  const usb_device_desc_t *desc;
  const usb_config_desc_t *config;
  if (usb_host_get_device_descriptor(device, &desc) != ESP_OK ||
      usb_host_get_active_config_descriptor(device, &config) != ESP_OK || !claim(config)) {
    usb_host_device_close(client, device);
    device = nullptr;
    return;
  }
  // The C3 and S3 report their MAC as the serial number.
  mac[0] = 0;
  usb_device_info_t info;
  if (usb_host_device_info(device, &info) == ESP_OK && info.str_desc_serial_num) {
    const usb_str_desc_t *s = info.str_desc_serial_num;
    size_t n = (s->bLength - 2) / 2;
    if (n >= sizeof(mac)) n = sizeof(mac) - 1;
    for (size_t i = 0; i < n; i++) mac[i] = static_cast<char>(s->wData[i]);
    mac[n] = 0;
  }
  connected = true;
  at_line_start = true;
  usb_host_transfer_submit(in_xfer);
  // A Pico only sends while DTR is up. Espressif's port is left alone:
  // its control lines can reset the chip.
  if (desc->idVendor != ESPRESSIF_VID) {
    usb_setup_packet_t *setup = reinterpret_cast<usb_setup_packet_t *>(ctrl_xfer->data_buffer);
    setup->bmRequestType = 0x21;
    setup->bRequest = 0x22;  // SET_CONTROL_LINE_STATE
    setup->wValue = 1;       // DTR
    setup->wIndex = 0;
    setup->wLength = 0;
    ctrl_xfer->num_bytes = sizeof(usb_setup_packet_t);
    ctrl_xfer->device_handle = device;
    ctrl_xfer->bEndpointAddress = 0;
    usb_host_transfer_submit_control(client, ctrl_xfer);
  }
}

void detach() {
  connected = false;
  // Let the cancelled transfers come back before releasing.
  for (int i = 0; i < 5; i++) usb_host_client_handle_events(client, pdMS_TO_TICKS(20));
  if (claimed >= 0) usb_host_interface_release(client, device, claimed);
  claimed = -1;
  usb_host_device_close(client, device);
  device = nullptr;
  xSemaphoreGive(out_free);
}

void library_task(void *) {
  for (;;) {
    uint32_t flags;
    usb_host_lib_handle_events(portMAX_DELAY, &flags);
  }
}

void client_task(void *) {
  uint32_t last_hello = 0;
  for (;;) {
    usb_host_client_handle_events(client, pdMS_TO_TICKS(100));
    if (gone && device) {
      gone = false;
      detach();
    }
    if (new_address) {
      uint8_t address = new_address;
      new_address = 0;
      attach(address);
      last_hello = 0;
    }
    // Written from this task only, and only between the Hive's lines.
    if (connected && at_line_start && (!last_hello || millis() - last_hello > 4000)) {
      last_hello = millis();
      char hello[64];
      int n = snprintf(hello, sizeof(hello), "{\"relay\":{\"hive_mac\":\"%s\"}}\n", mac);
      xStreamBufferSend(rx, hello, n, 0);
    }
  }
}

class UsbHive : public Stream {
 public:
  int available() override { return xStreamBufferBytesAvailable(rx) + (held >= 0); }
  int peek() override {
    if (held < 0) held = take();
    return held;
  }
  int read() override {
    int c = held >= 0 ? held : take();
    held = -1;
    return c;
  }
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t *data, size_t len) override {
    size_t done = 0;
    while (connected && done < len) {
      if (xSemaphoreTake(out_free, pdMS_TO_TICKS(200)) != pdTRUE) break;
      size_t n = len - done < XFER ? len - done : XFER;
      memcpy(out_xfer->data_buffer, data + done, n);
      out_xfer->num_bytes = n;
      if (usb_host_transfer_submit(out_xfer) != ESP_OK) {
        xSemaphoreGive(out_free);
        break;
      }
      done += n;
    }
    return done;
  }

 private:
  int held = -1;
  int take() {
    uint8_t c;
    return xStreamBufferReceive(rx, &c, 1, 0) == 1 ? c : -1;
  }
};

UsbHive usb_hive;

}  // namespace

bool hive_link_usb() { return false; }
Stream &hive_port() { return usb_hive; }

void hive_port_begin() {
  rx = xStreamBufferCreate(RX_BUFFER, 1);
  out_free = xSemaphoreCreateBinary();
  xSemaphoreGive(out_free);
  usb_host_config_t host = {};
  host.intr_flags = ESP_INTR_FLAG_LEVEL1;
  ESP_ERROR_CHECK(usb_host_install(&host));
  usb_host_client_config_t config = {};
  config.max_num_event_msg = 5;
  config.async.client_event_callback = on_event;
  ESP_ERROR_CHECK(usb_host_client_register(&config, &client));
  usb_host_transfer_alloc(XFER, 0, &in_xfer);
  usb_host_transfer_alloc(XFER, 0, &out_xfer);
  usb_host_transfer_alloc(64, 0, &ctrl_xfer);
  in_xfer->callback = in_done;
  out_xfer->callback = out_done;
  ctrl_xfer->callback = ctrl_done;
  xTaskCreate(library_task, "usb_lib", 4096, nullptr, 3, nullptr);
  xTaskCreate(client_task, "usb_hive", 4096, nullptr, 3, nullptr);
}

#endif
