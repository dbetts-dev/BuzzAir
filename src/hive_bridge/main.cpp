// Hive Bridge — phase 1: Wi-Fi provisioning only.
//
// Board: Adafruit ESP32-S3 Feather w/ STEMMA QT (PID 5323 assumed — 8 MB
// flash, no PSRAM; this is board #10 on the bench). If it turns out to
// be the 4 MB flash + 2 MB PSRAM version (PID 5477) instead, change
// platformio.ini's `board =` from `adafruit_feather_esp32s3_nopsram` to
// `adafruit_feather_esp32s3`. Wrong choice here is a build-time PSRAM
// config mismatch, not a bricked board.
//
// This phase only gets the board onto Wi-Fi and keeps it there across
// reboots. It does NOT yet:
//   - host BuzzAirHive or the Pico over USB (phase 2)
//   - uplink to the VPS (phase 3)
// See docs/hive-bridge.md.
//
// The OLED (STEMMA QT, SSD1306 driver, 128x64, addr 0x3D) shows which
// state the board is in, so this is checkable without a laptop.
//
// Flow:
//   - Boot with saved Wi-Fi credentials -> try to join them (15 s).
//   - No credentials, or the join fails -> put up our own AP
//     ("HiveBridge-xxxxxx", last 3 MAC bytes) with a captive-portal
//     page at 192.168.4.1 asking for an SSID + password. Most phones
//     and laptops pop this up on their own after joining the AP;
//     anything else, browse to 192.168.4.1 by hand.
//   - Submitting the form saves the credentials to NVS and reboots to
//     try them. A wrong password just lands back on the same AP, so
//     there's no dead end — re-submit with the right one.
//   - Press BOOT (GPIO0) while the screen offers it, just after
//     power-on, to forget saved credentials and force the AP. Holding it
//     *during* power-on instead starts the chip's ROM download mode.

#include <Arduino.h>
#include <WiFi.h>
#include <esp_mac.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

namespace {

constexpr char HIVE_BRIDGE_FW_VERSION[] = "0.1.0";
constexpr uint32_t STA_JOIN_TIMEOUT_MS = 15000;
constexpr uint32_t FORGET_WINDOW_MS = 3000;
// BOOT button, GPIO0 — a strapping pin; only ever read after boot, same
// rule as BUTTON_PIN in lib/common/config.h for the other boards.
constexpr uint8_t BOOT_BUTTON_PIN = 0;

Preferences prefs;
WebServer server(80);
DNSServer dns;
Adafruit_SSD1306 display(128, 64, &Wire, -1);

bool ap_mode = false;
bool oled_ok = false;
String ap_ssid;

void oled_lines(const String &l1, const String &l2 = "", const String &l3 = "",
                const String &l4 = "") {
  display.clearDisplay();
  display.setCursor(0, 0);
  display.println(l1);
  display.println(l2);
  display.println(l3);
  display.println(l4);
  display.display();
}

String html_form(const String &message = "") {
  String s =
      "<!DOCTYPE html><html><head><meta name=viewport "
      "content='width=device-width,initial-scale=1'>"
      "<title>Hive Bridge setup</title></head>"
      "<body style='font-family:sans-serif;max-width:420px;margin:2em auto'>"
      "<h2>Hive Bridge Wi-Fi setup</h2>";
  if (message.length()) {
    s += "<p style='color:#b00020'>" + message + "</p>";
  }
  s +=
      "<form method='POST' action='/save'>"
      "<p>Network name (SSID)<br>"
      "<input name='ssid' style='width:100%' autofocus></p>"
      "<p>Password<br>"
      "<input name='pass' type='password' style='width:100%'></p>"
      "<p><button type='submit' style='width:100%;padding:0.6em'>"
      "Join</button></p>"
      "</form></body></html>";
  return s;
}

// Captive-portal catch-all: every unmatched path (including the OS's
// own connectivity-check URLs, e.g. /generate_204, /hotspot-detect.html)
// gets the same setup page, so phones pop it up on their own.
void handle_not_found() { server.send(200, "text/html", html_form()); }

void handle_save() {
  String ssid = server.arg("ssid");
  String pass = server.arg("pass");
  if (ssid.isEmpty()) {
    server.send(200, "text/html", html_form("Network name can't be blank."));
    return;
  }
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  server.send(200, "text/html",
              "<html><body style='font-family:sans-serif;max-width:420px;"
              "margin:2em auto'><h2>Saved.</h2><p>Rebooting to join " +
                  ssid + "&hellip;</p></body></html>");
  delay(1500);
  ESP.restart();
}

void start_ap() {
  ap_mode = true;
  // The factory MAC from eFuse: WiFi.macAddress() leaves the buffer
  // untouched unless the station interface is running.
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char name[24];
  snprintf(name, sizeof(name), "HiveBridge-%02X%02X%02X", mac[3], mac[4], mac[5]);
  ap_ssid = name;

  WiFi.mode(WIFI_AP);
  WiFi.softAP(ap_ssid.c_str());
  IPAddress ip = WiFi.softAPIP();  // 192.168.4.1 by default

  dns.start(53, "*", ip);  // answer every lookup with our own IP

  server.on("/", HTTP_GET, []() { server.send(200, "text/html", html_form()); });
  server.on("/save", HTTP_POST, handle_save);
  server.onNotFound(handle_not_found);
  server.begin();

  oled_lines("Hive Bridge", "AP: " + ap_ssid, "http://" + ip.toString(),
             "join & open that addr");
  Serial.printf("[hive_bridge] AP %s up, http://%s\n", ap_ssid.c_str(),
                ip.toString().c_str());
}

// Tries the saved SSID (if any). Returns true and leaves Wi-Fi connected
// on success; returns false (caller falls back to start_ap()) otherwise.
bool try_join_saved() {
  String ssid = prefs.getString("ssid", "");
  if (ssid.isEmpty()) return false;
  String pass = prefs.getString("pass", "");

  oled_lines("Hive Bridge", "joining:", ssid, "...");
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), pass.c_str());

  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < STA_JOIN_TIMEOUT_MS) {
    delay(250);
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[hive_bridge] join failed, falling back to AP");
    return false;
  }
  oled_lines("Hive Bridge", "joined:", ssid, WiFi.localIP().toString());
  Serial.printf("[hive_bridge] joined %s, ip %s\n", ssid.c_str(),
                WiFi.localIP().toString().c_str());
  return true;
}

}  // namespace

void setup() {
  Serial.begin(115200);
  pinMode(BOOT_BUTTON_PIN, INPUT_PULLUP);

  Wire.begin();  // Feather's STEMMA QT pins, wired by the board variant
  delay(250);  // the panel is still powering up and ignores I2C until then
  display.begin(SSD1306_SWITCHCAPVCC, 0x3D);
  Wire.beginTransmission(0x3D);
  oled_ok = Wire.endTransmission() == 0;  // begin() succeeds with no panel
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  oled_lines("Hive Bridge", String("fw ") + HIVE_BRIDGE_FW_VERSION, "booting...");

  prefs.begin("hivebridge", false);

  bool forget = false;
  if (!prefs.getString("ssid", "").isEmpty()) {
    oled_lines("Hive Bridge", "press BOOT now to", "forget saved Wi-Fi");
    uint32_t start = millis();
    while (!forget && millis() - start < FORGET_WINDOW_MS) {
      forget = (digitalRead(BOOT_BUTTON_PIN) == LOW);
      delay(10);
    }
  }
  if (forget) {
    Serial.println("[hive_bridge] BOOT pressed: forgetting saved Wi-Fi");
    prefs.remove("ssid");
    prefs.remove("pass");
  }

  if (!forget && try_join_saved()) {
    ap_mode = false;
    // Phase 1 ends here: on the venue Wi-Fi, nothing else running yet.
    // Phase 2 adds hosting BuzzAirHive/the Pico over USB; phase 3 adds
    // the VPS uplink.
  } else {
    start_ap();
  }
}

// Boot messages are gone before a laptop can reopen the native USB
// port, so repeat the state for the serial monitor.
void print_status() {
  static uint32_t last = 0;
  if (millis() - last < 5000) return;
  last = millis();
  Serial.printf("[hive_bridge] fw %s oled=%s ", HIVE_BRIDGE_FW_VERSION,
                oled_ok ? "ok" : "MISSING");
  Serial.print("i2c=");
  for (uint8_t addr = 8; addr < 120; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) Serial.printf("0x%02X,", addr);
  }
  Serial.print(" ");
  if (ap_mode) {
    Serial.printf("ap %s http://%s clients=%d\n", ap_ssid.c_str(),
                  WiFi.softAPIP().toString().c_str(), WiFi.softAPgetStationNum());
  } else {
    Serial.printf("sta %s ssid=%s ip=%s\n",
                  WiFi.status() == WL_CONNECTED ? "joined" : "LOST",
                  WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
  }
}

void loop() {
  print_status();
  if (ap_mode) {
    dns.processNextRequest();
    server.handleClient();
  }
  // STA idle for phase 1 — nothing else to service yet.
}
