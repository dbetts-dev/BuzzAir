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
#include <ESPmDNS.h>
#include <Preferences.h>

#include "console.h"
#include "ota.h"
#include "screen.h"

namespace {

constexpr char HIVE_BRIDGE_FW_VERSION[] = "1.2.6";
constexpr char HOST_NAME[] = "buzzair";
constexpr uint32_t STA_JOIN_TIMEOUT_MS = 15000;
constexpr uint32_t REJOIN_AFTER_MS = 120000;
constexpr uint32_t FORGET_WINDOW_MS = 3000;
// BOOT button (GPIO9 on the C3, GPIO0 on the Feathers) — a strapping
// pin; only ever read after boot, same rule as BUTTON_PIN in
// lib/common/config.h for the other boards.
#ifdef CONFIG_IDF_TARGET_ESP32C3
constexpr uint8_t BOOT_BUTTON_PIN = 9;
#else
constexpr uint8_t BOOT_BUTTON_PIN = 0;
#endif

Preferences prefs;
WebServer server(80);
DNSServer dns;

bool ap_mode = false;
bool oled_ok = false;
String ap_ssid;

void oled_lines(const String &l1, const String &l2 = "", const String &l3 = "",
                const String &l4 = "") {
  screen_lines(l1, l2, l3, l4);
}

String html_escape(const String &in) {
  String out;
  for (size_t i = 0; i < in.length(); i++) {
    switch (in[i]) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&#39;"; break;
      default: out += in[i];
    }
  }
  return out;
}

// The networks in range as a tap-to-pick list, strongest first.
String network_list;

void scan_networks() {
  // The radio refuses to scan while it is joining a network, and after a
  // failed join the core keeps retrying the saved one: stop that first.
  WiFi.setAutoReconnect(false);
  int n = WIFI_SCAN_FAILED;
  for (int attempt = 0; attempt < 3 && n < 0; attempt++) {
    WiFi.disconnect();
    delay(200);
    n = WiFi.scanNetworks();  // blocks a few seconds
    Serial.printf("[hive_bridge] scan: %d networks\n", n);  // < 0: refused
  }
  String list, seen = "\n";
  // Results come sorted by signal, so the first of each name is the best.
  for (int i = 0; i < n; i++) {
    String name = WiFi.SSID(i);
    if (name.isEmpty() || seen.indexOf("\n" + name + "\n") >= 0) continue;
    seen += name + "\n";
    int rssi = WiFi.RSSI(i);
    int bars = rssi > -60 ? 3 : rssi > -75 ? 2 : 1;
    list += "<label class=net><input type=radio name=pick value=\"" +
            html_escape(name) + "\"><span class=nm>" + html_escape(name) +
            "</span><small>" +
            (WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "open &middot; " : "") +
            "</small><i class=\"sig s" + String(bars) + "\"><b></b><b></b><b></b></i></label>";
  }
  WiFi.scanDelete();
  if (list.length()) network_list = list;
  else if (n < 0) network_list = "<p>The scan didn't run. Tap Scan again.</p>";
  else network_list = "<p>No networks found.</p>";
}

#define BEE_SVG "<svg viewBox=\"0 0 16 10\" width=\"160\" height=\"100\" shape-rendering=\"crispEdges\" role=\"img\" aria-label=\"BuzzAir bee\"><rect x=\"2\" y=\"0\" width=\"1\" height=\"1\" fill=\"#d9cdb8\"/><rect x=\"10\" y=\"0\" width=\"1\" height=\"1\" fill=\"#9fd8ff\"/><rect x=\"11\" y=\"0\" width=\"1\" height=\"1\" fill=\"#9fd8ff\"/><rect x=\"12\" y=\"0\" width=\"1\" height=\"1\" fill=\"#9fd8ff\"/><rect x=\"3\" y=\"1\" width=\"1\" height=\"1\" fill=\"#d9cdb8\"/><rect x=\"9\" y=\"1\" width=\"1\" height=\"1\" fill=\"#9fd8ff\"/><rect x=\"10\" y=\"1\" width=\"1\" height=\"1\" fill=\"#9fd8ff\"/><rect x=\"11\" y=\"1\" width=\"1\" height=\"1\" fill=\"#9fd8ff\"/><rect x=\"12\" y=\"1\" width=\"1\" height=\"1\" fill=\"#9fd8ff\"/><rect x=\"13\" y=\"1\" width=\"1\" height=\"1\" fill=\"#9fd8ff\"/><rect x=\"4\" y=\"2\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"5\" y=\"2\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"6\" y=\"2\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"7\" y=\"2\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"8\" y=\"2\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"9\" y=\"2\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"10\" y=\"2\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"11\" y=\"2\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"12\" y=\"2\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"13\" y=\"2\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"15\" y=\"2\" width=\"1\" height=\"1\" fill=\"#9fd8ff\"/><rect x=\"2\" y=\"3\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"3\" y=\"3\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"4\" y=\"3\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"5\" y=\"3\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"6\" y=\"3\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"7\" y=\"3\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"8\" y=\"3\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"9\" y=\"3\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"10\" y=\"3\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"11\" y=\"3\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"12\" y=\"3\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"13\" y=\"3\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"14\" y=\"3\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"1\" y=\"4\" width=\"1\" height=\"1\" fill=\"#ffffff\"/><rect x=\"2\" y=\"4\" width=\"1\" height=\"1\" fill=\"#ffffff\"/><rect x=\"3\" y=\"4\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"4\" y=\"4\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"5\" y=\"4\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"6\" y=\"4\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"7\" y=\"4\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"8\" y=\"4\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"9\" y=\"4\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"10\" y=\"4\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"11\" y=\"4\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"12\" y=\"4\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"13\" y=\"4\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"14\" y=\"4\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"15\" y=\"4\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"1\" y=\"5\" width=\"1\" height=\"1\" fill=\"#ffffff\"/><rect x=\"2\" y=\"5\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"3\" y=\"5\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"4\" y=\"5\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"5\" y=\"5\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"6\" y=\"5\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"7\" y=\"5\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"8\" y=\"5\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"9\" y=\"5\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"10\" y=\"5\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"11\" y=\"5\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"12\" y=\"5\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"13\" y=\"5\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"14\" y=\"5\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"15\" y=\"5\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"2\" y=\"6\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"3\" y=\"6\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"4\" y=\"6\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"5\" y=\"6\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"6\" y=\"6\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"7\" y=\"6\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"8\" y=\"6\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"9\" y=\"6\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"10\" y=\"6\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"11\" y=\"6\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"12\" y=\"6\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"13\" y=\"6\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"14\" y=\"6\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"4\" y=\"7\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"5\" y=\"7\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"6\" y=\"7\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"7\" y=\"7\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"8\" y=\"7\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"9\" y=\"7\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"10\" y=\"7\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"11\" y=\"7\" width=\"1\" height=\"1\" fill=\"#5a3b0a\"/><rect x=\"12\" y=\"7\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"13\" y=\"7\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"5\" y=\"8\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"6\" y=\"8\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"7\" y=\"8\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"8\" y=\"8\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"9\" y=\"8\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"10\" y=\"8\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"11\" y=\"8\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"12\" y=\"8\" width=\"1\" height=\"1\" fill=\"#f2b630\"/><rect x=\"6\" y=\"9\" width=\"1\" height=\"1\" fill=\"#d9cdb8\"/></svg>"
// Shared page head, in the console's colors. 16px inputs: iPhones zoom
// in on anything smaller.
String page_head() {
  return "<!DOCTYPE html><html><head><meta charset=utf-8>"
         "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
         "<meta name=theme-color content=#15110c>"
         "<title>BuzzAir setup</title><style>"
         "*{box-sizing:border-box}"
         "body{margin:0;background:#15110c;color:#fbf7ee;"
         "font:16px/1.45 'Nunito Sans','Segoe UI',system-ui,-apple-system,sans-serif}"
         "main{max-width:440px;margin:0 auto;padding:20px 16px 40px;overflow-wrap:anywhere}"
         ".brand{display:flex;align-items:center;gap:12px;margin:4px 0 20px;"
         "font-size:24px;font-weight:700}"
         ".brand span{color:#f2b630;font-weight:600}"
         ".logo{width:48px;height:48px;border-radius:14px;background:#f2b630;"
         "display:flex;align-items:center;justify-content:center;font-size:28px;"
         "box-shadow:0 0 0 4px #f2b63033}"
         ".card{background:#241e16;border:1px solid #ffffff14;border-radius:14px;"
         "padding:18px;margin-bottom:16px}"
         "h2{font-size:18px;margin:0 0 4px}"
         ".sub{color:#a89c88;margin:0 0 12px;font-size:14px}"
         ".over{color:#a89c88;font-size:12px;letter-spacing:.08em;text-transform:uppercase;"
         "margin:0 0 8px}"
         "label.l{display:block;color:#d9cdb8;font-size:14px;margin:14px 0 6px}"
         "input[type=text],input[type=password]{width:100%;font-size:16px;"
         "padding:12px;color:#fbf7ee;background:#15110c;border:1px solid #ffffff2a;"
         "border-radius:10px}"
         "input:focus{outline:2px solid #f2b630;outline-offset:1px}"
         "button,.btn{display:block;width:100%;text-align:center;font-weight:600;font-size:16px;"
         "font-family:inherit;padding:14px;border-radius:10px;border:1px solid #ffffff22;"
         "background:#3a3024;color:#fbf7ee;cursor:pointer;text-decoration:none;margin-top:10px}"
         "button.pri{background:#f2b630;color:#1f1a14;border-color:#f2b630}"
         ".net{display:flex;align-items:center;gap:10px;padding:12px 4px;"
         "border-bottom:1px solid #ffffff14;cursor:pointer}"
         ".net:last-child{border-bottom:0}"
         ".net input{accent-color:#f2b630;width:18px;height:18px}"
         ".nm{flex:1;min-width:0}.net small{color:#a89c88}"
         ".sig{display:inline-flex;align-items:flex-end;gap:2px;height:16px}"
         ".sig b{width:4px;background:#ffffff26;border-radius:1px}"
         ".sig b:nth-child(1){height:6px}.sig b:nth-child(2){height:11px}"
         ".sig b:nth-child(3){height:16px}"
         ".s1 b:nth-child(1),.s2 b:nth-child(-n+2),.s3 b{background:#f2b630}"
         ".err{background:#ff5c5c14;border:1px solid #ff5c5c66;border-radius:10px;"
         "padding:10px 12px;color:#ff9a9a;margin-bottom:14px}"
         ".hero{text-align:center;margin:8px 0 18px}"
         "h1{font-size:30px;line-height:1.15;margin:10px 0 6px}"
         ".tag{color:#d9cdb8;margin:0}"
         ".lead{text-align:center;font-weight:700;margin:22px 0 6px;color:#d9cdb8}"
         ".big{display:block;width:100%;text-align:center;font-weight:600;font-size:20px;"
         "font-family:inherit;text-transform:uppercase;letter-spacing:.04em;padding:18px;"
         "border-radius:999px;border:0;background:#f2b630;color:#1f1a14;cursor:pointer;"
         "text-decoration:none;margin:0}"
         "button.big{background:#3a3024;color:#fbf7ee;border:1px solid #ffffff22}"
         ".sub2{color:#a89c88;font-size:14px;text-align:center;margin:10px 8px 22px}"
         "a{color:#f2b630}.fine{color:#a89c88;font-size:13px;text-align:center}"
         "</style></head><body><main>"
         "<div class=brand><span class=logo role=img aria-label=bee>&#x1F41D;</span>"
         "<div>BuzzAir <span>Hive Bridge</span></div></div>";
}

// The welcome page: two big choices, like a phone's captive-portal sheet.
String html_landing() {
  String s = page_head();
  s += "<div class=hero>" BEE_SVG "<h1>Welcome to BuzzAir</h1>"
       "<p class=tag>The Hive Bridge: game console, judge and server link.</p></div>"
       "<p class=lead>Next steps</p>"
       "<a class=big href=/wifi>Wi-Fi settings</a>"
       "<p class=sub2>Join your venue's Wi-Fi, so the Bridge can reach the internet.</p>"
       "<form method=POST action=/apconsole><button class=big type=submit>"
       "To the console</button></form>"
       "<p class=sub2>Just trying it out? Use the console right here, with no router "
       "and no server uplink.</p>"
       "<p class=fine>BuzzAir &middot; fw " + String(HIVE_BRIDGE_FW_VERSION) + "</p>"
       "</main></body></html>";
  return s;
}

String html_form(const String &message = "") {
  String s = page_head();
  if (message.length()) s += "<div class=err>" + message + "</div>";
  s += "<form method=POST action=/save><div class=card>"
       "<h2>Join your Wi-Fi</h2>"
       "<p class=sub>Pick the network the Bridge should use. 2.4 GHz only.</p>" +
       network_list +
       "<a class=btn href=/scan>Scan again</a>"
       "<label class=l>Hidden network? Type its name</label>"
       "<input type=text name=ssid autocapitalize=off autocorrect=off>"
       "<label class=l>Wi-Fi password</label><input type=password name=pass>"
       "<label class=l>Console password (optional)</label>"
       "<input type=password name=console>"
       "<p class=sub style='margin-top:6px'>Stops others on the network from using the "
       "console. Leave blank for none.</p>"
       "<button class=pri type=submit>Save and join</button></div></form>"
       "<a class=btn href=/>Back</a>"
       "<p class=fine>BuzzAir &middot; fw " + String(HIVE_BRIDGE_FW_VERSION) + "</p>"
       "</main></body></html>";
  return s;
}

// Captive-portal catch-all: every unmatched path (including the OS's
// own connectivity-check URLs, e.g. /generate_204, /hotspot-detect.html)
// gets the same setup page, so phones pop it up on their own.
void handle_not_found() { server.send(200, "text/html", html_landing()); }

void handle_scan() {
  scan_networks();
  server.sendHeader("Location", "/wifi");
  server.send(302, "text/plain", "");
}

void handle_save() {
  String ssid = server.arg("ssid");  // typed name wins over the list
  if (ssid.isEmpty()) ssid = server.arg("pick");
  String pass = server.arg("pass");
  if (ssid.isEmpty()) {
    server.send(200, "text/html", html_form("Pick a network or type its name."));
    return;
  }
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  prefs.putString("conpw", server.arg("console"));
  prefs.remove("session");  // signs every browser out
  prefs.remove("mode");
  server.send(200, "text/html",
              page_head() + "<div class=card><h2>Saved.</h2><p>Rebooting to join <b>" +
                  html_escape(ssid) +
                  "</b>&hellip;</p>"
                  "<p>This setup network now disappears. Put your phone or laptop "
                  "back on <b>" + html_escape(ssid) +
                  "</b>, wait about 20 seconds, then open the console:</p>"
                  "<a class=btn href=\"http://" + HOST_NAME + ".local/\">http://" +
                  HOST_NAME + ".local</a>"
                  "<p class=sub>If this setup network comes back, the join failed: "
                  "check the password.</p></div></main></body></html>");
  delay(1500);
  ESP.restart();
}

void handle_apconsole() {
  prefs.putString("mode", "apcon");
  server.send(200, "text/html",
              page_head() + "<div class=card><h2>Starting the console&hellip;</h2>"
                  "<p>The Bridge is restarting. The network <b>" + html_escape(ap_ssid) +
                  "</b> drops for a few seconds. Rejoin it, then open:</p>"
                  "<a class=btn href=\"http://192.168.4.1/\">http://192.168.4.1</a>"
                  "</div></main></body></html>");
  delay(1500);
  ESP.restart();
}

void make_ap_name() {
  // The factory MAC from eFuse: WiFi.macAddress() leaves the buffer
  // untouched unless the station interface is running.
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char name[24];
  snprintf(name, sizeof(name), "HiveBridge-%02X%02X%02X", mac[3], mac[4], mac[5]);
  ap_ssid = name;
}

// The console on our own network, for a venue with no router.
bool ap_console = false;

void start_ap_console() {
  ap_console = true;
  make_ap_name();
  WiFi.setHostname(HOST_NAME);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(ap_ssid.c_str());
  IPAddress ip = WiFi.softAPIP();
  dns.start(53, "*", ip);  // any name typed on this network reaches the console
  console_begin(HIVE_BRIDGE_FW_VERSION);
  if (MDNS.begin(HOST_NAME)) MDNS.addService("http", "tcp", 80);
  oled_lines("Hive Bridge", "AP: " + ap_ssid, "http://" + ip.toString(), "console, no router");
  Serial.printf("[hive_bridge] AP console %s up, http://%s\n", ap_ssid.c_str(),
                ip.toString().c_str());
}

void start_ap() {
  ap_mode = true;
  make_ap_name();

  WiFi.mode(WIFI_AP_STA);  // the station half is only for scanning
  scan_networks();
  WiFi.softAP(ap_ssid.c_str());
  IPAddress ip = WiFi.softAPIP();  // 192.168.4.1 by default

  dns.start(53, "*", ip);  // answer every lookup with our own IP

  server.on("/", HTTP_GET, []() { server.send(200, "text/html", html_landing()); });
  server.on("/wifi", HTTP_GET, []() { server.send(200, "text/html", html_form()); });
  server.on("/scan", HTTP_GET, handle_scan);
  server.on("/save", HTTP_POST, handle_save);
  server.on("/apconsole", HTTP_POST, handle_apconsole);
  server.onNotFound(handle_not_found);
  server.begin();

  oled_lines("Hive Bridge", "AP: " + ap_ssid, "http://" + ip.toString(),
             "join, then open it");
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
  WiFi.setHostname(HOST_NAME);  // before mode(): the router's client list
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
  Serial.setRxBufferSize(16384);  // a status reply is a few KB
  Serial.begin(115200);
  ota_boot_check();  // may go back to the previous firmware
  pinMode(BOOT_BUTTON_PIN, INPUT_PULLUP);

#if defined(PIN_NEOPIXEL) && defined(NEOPIXEL_POWER)
  // Color comes from the board's own NeoPixel: bee yellow, dim.
  pinMode(NEOPIXEL_POWER, OUTPUT);
  digitalWrite(NEOPIXEL_POWER, HIGH);
  neopixelWrite(PIN_NEOPIXEL, 40, 24, 0);
#endif

  oled_ok = screen_begin();
#ifdef HIVE_BRIDGE_NO_SCREEN
  oled_ok = true;  // nothing to be missing
#endif
  oled_lines("Hive Bridge", String("fw ") + HIVE_BRIDGE_FW_VERSION, "booting...");

  prefs.begin("hivebridge", false);

  bool forget = false;
  String mode = prefs.getString("mode", "");
  if (!prefs.getString("ssid", "").isEmpty() || mode == "apcon") {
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
    prefs.remove("mode");
    mode = "";
  }

  if (mode == "apcon") {
    start_ap_console();
  } else if (mode == "setup") {  // the console's Wi-Fi setup button
    prefs.remove("mode");
    start_ap();
  } else if (!forget && try_join_saved()) {
    ap_mode = false;
    WiFi.setSleep(false);  // power saving adds ~100 ms to every reply
    console_begin(HIVE_BRIDGE_FW_VERSION);
    // http://buzzair.local, so nobody needs to know the IP address.
    if (MDNS.begin(HOST_NAME)) MDNS.addService("http", "tcp", 80);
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
  // One printf per line: the console's commands share this port.
  if (ap_mode || ap_console) {
    Serial.printf("[hive_bridge] fw %s oled=%s ap %s http://%s clients=%d\n",
                  HIVE_BRIDGE_FW_VERSION, oled_ok ? "ok" : "MISSING", ap_ssid.c_str(),
                  WiFi.softAPIP().toString().c_str(), WiFi.softAPgetStationNum());
  } else {
    Serial.printf("[hive_bridge] fw %s oled=%s sta %s ssid=%s ip=%s\n",
                  HIVE_BRIDGE_FW_VERSION, oled_ok ? "ok" : "MISSING",
                  WiFi.status() == WL_CONNECTED ? "joined" : "LOST",
                  WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
  }
}

void loop() {
  print_status();
  ota_tick();
  if (ap_console) {
    dns.processNextRequest();
    console_loop();
  } else if (ap_mode) {
    dns.processNextRequest();
    server.handleClient();
    // The router may simply have come up after us: try the saved network
    // again, unless someone is using the setup page.
    if (millis() > REJOIN_AFTER_MS && !WiFi.softAPgetStationNum() &&
        prefs.getString("ssid", "").length())
      ESP.restart();
  } else {
    console_loop();
  }
  delay(1);  // the S2 has one core: leave time for Wi-Fi
}
