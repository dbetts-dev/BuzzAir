// The power meter on Wi-Fi (fw 3.0), modelled on the Hive Bridge.
//
// Everything here runs in its own task at the same priority as loop(),
// below the sampler, so Wi-Fi and web traffic never delay a reading.
//
// Flow:
//   - Saved network -> join it (5 GHz only on the C5 unless set to
//     "any band"). Console at http://buzzair-meter.local or its IP.
//   - No network, or the join fails -> the meter's own network
//     "BuzzAir-Meter-xxxxxx" (open, 5 GHz ch 36 on the C5, else ch 1:
//     never the Hive's ch 11). Phones pop up the welcome page; the
//     console is at http://192.168.4.1. While nobody is on it, the
//     meter tries the saved network again every 3 minutes.
//   - Wi-Fi off ('o', remembered): USB only, no radio at all.
//
// Pages: /           the Power Console (tools/power_console.html)
//        /setup      welcome: console or Wi-Fi settings
//        /wifi       pick a network, password, band, console password
//        /update     firmware upload from the browser
//        /api/...    data, commands, marks, CSV (same API as the
//                    laptop's tools/power_console.py)
// The Wi-Fi password is typed into the meter's own page and kept in its
// NVS; it is never shown again (the form leaves it blank).
// Optional console password: every page then asks for it (user
// "buzzair"). It is also the OTA password; without one, OTA uses the
// Wi-Fi password, and on the setup network with neither, none.
//
// USB commands: W<ssid>TAB<password> saves a network; O Wi-Fi on,
// o Wi-Fi off; X forgets the network and console password.

#include "meter_net.h"

#include <ArduinoOTA.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_mac.h>

#include "meter_store.h"

extern volatile bool sampler_run;
extern const char PAGE[] asm("_binary_tools_power_console_html_start");
extern const char PAGE_END[] asm("_binary_tools_power_console_html_end");


namespace {

constexpr const char *HOST = "buzzair-meter";
constexpr uint32_t JOIN_TIMEOUT_MS = 25000;
constexpr uint32_t RETRY_EVERY_MS = 180000;
constexpr uint32_t MAX_SEND = 1500;  // lines per /api/data reply

#if defined(SOC_WIFI_SUPPORT_5G) && SOC_WIFI_SUPPORT_5G && \
    ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 4, 2)
constexpr bool HAS_5G = true;
#else
constexpr bool HAS_5G = false;
#endif

enum class Mode { OFF, JOINING, STA, AP };

Preferences prefs;
WebServer server(80);
DNSServer dns;
volatile Mode mode = Mode::OFF;
volatile bool busy = false;
volatile int pending = 0;  // 1 restart Wi-Fi, 2 turn it off
bool web_up = false, dns_up = false, ota_up = false;
uint32_t mode_ms = 0, retry_ms = 0;
String ap_ssid, network_list;

String esc(const String &in) {
  String out;
  for (size_t i = 0; i < in.length(); i++) {
    char c = in[i];
    if (c == '&') out += "&amp;";
    else if (c == '<') out += "&lt;";
    else if (c == '>') out += "&gt;";
    else if (c == '"') out += "&quot;";
    else if (c == '\'') out += "&#39;";
    else out += c;
  }
  return out;
}

String json_esc(const String &in) {
  String out;
  for (size_t i = 0; i < in.length(); i++) {
    char c = in[i];
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if ((uint8_t)c < 0x20) out += ' ';
    else out += c;
  }
  return out;
}

// The value of "key":"..." in a small JSON body (no nesting needed).
String json_str(const String &body, const char *key) {
  String k = String("\"") + key + "\"";
  int i = body.indexOf(k);
  if (i < 0) return "";
  i = body.indexOf(':', i + k.length());
  if (i < 0) return "";
  i = body.indexOf('"', i);
  if (i < 0) return "";
  String out;
  for (int j = i + 1; j < (int)body.length(); j++) {
    char c = body[j];
    if (c == '\\' && j + 1 < (int)body.length()) { out += body[++j]; continue; }
    if (c == '"') break;
    out += c;
  }
  return out;
}

bool want_5g() { return HAS_5G && prefs.getString("band", "5g") == "5g"; }

void set_band() {
#if defined(SOC_WIFI_SUPPORT_5G) && SOC_WIFI_SUPPORT_5G && \
    ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 4, 2)
  WiFi.setBandMode(want_5g() ? WIFI_BAND_MODE_5G_ONLY : WIFI_BAND_MODE_AUTO);
#endif
}

// ---- pages -------------------------------------------------------------
String page_head(const char *title) {
  return String("<!DOCTYPE html><html><head><meta charset=utf-8>"
         "<meta name=viewport content=\"width=device-width,initial-scale=1\">"
         "<meta name=theme-color content=#0e0c0a><title>") + title +
         "</title><style>"
         "*{box-sizing:border-box}body{margin:0;background:#0e0c0a;color:#f4efe6;"
         "font:16px/1.45 'Segoe UI',system-ui,-apple-system,sans-serif}"
         "main{max-width:460px;margin:0 auto;padding:20px 16px 40px;overflow-wrap:anywhere}"
         ".brand{display:flex;align-items:center;gap:12px;margin:4px 0 18px;font-size:22px;font-weight:700}"
         ".brand span{color:#f2b630;font-weight:600}"
         ".logo{width:44px;height:44px;border-radius:12px;background:#f2b630;color:#1b1408;"
         "display:flex;align-items:center;justify-content:center;font-size:26px}"
         ".card{background:#1a1713;border:1px solid #ffffff17;border-radius:14px;padding:18px;margin-bottom:16px}"
         "h1{font-size:28px;margin:6px 0}h2{font-size:18px;margin:0 0 4px}"
         ".sub{color:#a89c88;margin:0 0 12px;font-size:14px}"
         "label.l{display:block;color:#d9cdb8;font-size:14px;margin:14px 0 6px}"
         "input[type=text],input[type=password],input[type=file]{width:100%;font-size:16px;padding:12px;"
         "color:#f4efe6;background:#0e0c0a;border:1px solid #ffffff2a;border-radius:10px}"
         "button,.btn{display:block;width:100%;text-align:center;font-weight:600;font-size:16px;"
         "font-family:inherit;padding:14px;border-radius:10px;border:1px solid #ffffff22;"
         "background:#2b251d;color:#f4efe6;cursor:pointer;text-decoration:none;margin-top:10px}"
         ".pri{background:#f2b630;color:#1b1408;border-color:#f2b630}"
         ".net{display:flex;align-items:center;gap:10px;padding:12px 4px;border-bottom:1px solid #ffffff14}"
         ".net input{accent-color:#f2b630;width:18px;height:18px}.nm{flex:1}"
         ".net small,.fine{color:#a89c88;font-size:13px}.fine{text-align:center}"
         ".opt{display:flex;gap:10px;align-items:center;margin:8px 0;color:#d9cdb8}"
         ".opt input{accent-color:#f2b630;width:18px;height:18px}"
         ".err{background:#ff5c5c14;border:1px solid #ff5c5c66;border-radius:10px;padding:10px 12px;color:#ff9a9a;margin-bottom:14px}"
         "a{color:#f2b630}</style></head><body><main>"
         "<div class=brand><div class=logo>&#9889;</div><div>BuzzAir <span>Bench Meter</span></div></div>";
}

String page_end() {
  return "<p class=fine>BuzzAir Bench Meter &middot; fw " + String(METER_FW) +
         "</p></main></body></html>";
}

String html_setup() {
  String s = page_head("BuzzAir Bench Meter");
  s += "<div class=card><h1>Bench Meter</h1><p class=sub>Live current, voltage and energy "
       "from the INA228 on this board.</p>"
       "<a class='btn pri' href=/>Open the console</a>"
       "<a class=btn href=/wifi>Wi-Fi settings</a>"
       "<a class=btn href=/update>Firmware update</a></div>";
  if (mode == Mode::AP)
    s += "<p class=fine>You are on the meter's own network, " + esc(ap_ssid) +
         ". Join your Wi-Fi in Wi-Fi settings to reach the meter from your own "
         "network at http://" + String(HOST) + ".local.</p>";
  return s + page_end();
}

void scan_networks() {
  int n = WiFi.scanNetworks();
  String list, seen = "\n";
  for (int i = 0; i < n; i++) {
    String name = WiFi.SSID(i);
    if (name.isEmpty() || seen.indexOf("\n" + name + "\n") >= 0) continue;
    seen += name + "\n";
    int ch = WiFi.channel(i);
    list += "<label class=net><input type=radio name=pick value=\"" + esc(name) +
            "\"><span class=nm>" + esc(name) + "</span><small>" +
            (ch > 14 ? "5 GHz" : "2.4 GHz") + " &middot; " + String(WiFi.RSSI(i)) +
            " dBm</small></label>";
  }
  WiFi.scanDelete();
  network_list = list.length() ? list : "<p class=sub>No networks found.</p>";
}

String html_wifi(const String &msg = "") {
  String s = page_head("Wi-Fi settings");
  if (msg.length()) s += "<div class=err>" + msg + "</div>";
  String saved = prefs.getString("ssid", "");
  s += "<form method=POST action=/save><div class=card><h2>Join your Wi-Fi</h2>"
       "<p class=sub>The password goes only to this meter and is never shown again.";
  if (saved.length()) s += " Saved now: <b>" + esc(saved) + "</b>.";
  s += "</p>" + network_list +
       "<a class=btn href=/scan>Scan again</a>"
       "<label class=l>Or type the network name</label>"
       "<input type=text name=ssid autocapitalize=off autocorrect=off>"
       "<label class=l>Wi-Fi password</label><input type=password name=pass autocomplete=off>";
  if (HAS_5G) {
    bool g5 = want_5g();
    s += String("<label class=l>Band</label>"
         "<label class=opt><input type=radio name=band value=5g") + (g5 ? " checked" : "") +
         ">5 GHz only (recommended: stays off the Hive's channel)</label>"
         "<label class=opt><input type=radio name=band value=any" + (g5 ? "" : " checked") +
         ">Any band (2.4 GHz may crowd the Hive)</label>";
  }
  s += "<label class=l>Console password (optional)</label>"
       "<input type=password name=console autocomplete=off>"
       "<p class=sub>Asked for on every page (user <b>buzzair</b>) and used for "
       "updates. Leave blank for none.</p>"
       "<button class=pri type=submit>Save and join</button></div></form>"
       "<form method=POST action=/forget onsubmit=\"return confirm('Forget the saved network?')\">"
       "<button type=submit>Forget saved network</button></form>"
       "<a class=btn href=/setup>Back</a>";
  return s + page_end();
}

String html_update(const String &msg = "") {
  String s = page_head("Firmware update");
  if (msg.length()) s += "<div class=err>" + msg + "</div>";
  s += "<div class=card><h2>Firmware update</h2><p class=sub>Pick firmware.bin from "
       ".pio/build/power_meter_c5/. Readings pause while it loads, then the meter "
       "restarts. A bad file leaves the old firmware.</p>"
       "<form method=POST action=/update enctype=multipart/form-data>"
       "<input type=file name=fw accept=.bin>"
       "<button class=pri type=submit>Upload and install</button></form></div>"
       "<a class=btn href=/setup>Back</a>";
  return s + page_end();
}

// ---- access ------------------------------------------------------------
bool auth() {
  String pw = prefs.getString("conpw", "");
  if (pw.isEmpty() || server.authenticate("buzzair", pw.c_str())) return true;
  server.requestAuthentication(BASIC_AUTH, "BuzzAir Bench Meter");
  return false;
}

// A page on another site must not drive the meter through a browser.
bool same_origin() {
  String o = server.header("Origin");
  if (o.isEmpty()) return true;
  int p = o.indexOf("://");
  String host = p >= 0 ? o.substring(p + 3) : o;
  if (host == server.hostHeader()) return true;
  server.send(403, "application/json", "{\"error\":\"cross-origin\"}");
  return false;
}

// ---- API ---------------------------------------------------------------
void send_num(String &buf, float v, int dec) {
  if (isnan(v) || isinf(v)) { buf += "null"; return; }
  char tmp[24];
  snprintf(tmp, sizeof(tmp), "%.*f", dec, v);
  buf += tmp;
}

String info_json() {
  String kv = meter_info_kv(), out = "{";
  int start = 0;
  bool first = true;
  while (start < (int)kv.length()) {
    int end = kv.indexOf(',', start);
    if (end < 0) end = kv.length();
    String pair = kv.substring(start, end);
    int eq = pair.indexOf('=');
    if (eq > 0) {
      if (!first) out += ',';
      first = false;
      out += "\"" + json_esc(pair.substring(0, eq)) + "\":\"" +
             json_esc(pair.substring(eq + 1)) + "\"";
    }
    start = end + 1;
  }
  return out + "}";
}

void handle_data() {
  if (!auth()) return;
  uint32_t since = server.arg("since").toInt();
  long ep_arg = server.hasArg("epoch") ? server.arg("epoch").toInt() : -1;
  uint32_t first, end;
  store_range(&first, &end);
  uint32_t ep = store_epoch();
  if ((long)ep != ep_arg || since < first) since = first;
  if (since > end) since = end;
  uint32_t n = end - since;
  if (n > MAX_SEND) n = MAX_SEND;

  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", "");
  String buf;
  buf.reserve(2200);
  buf = "{\"epoch\":" + String(ep) + ",\"from\":" + String(since) + ",\"next\":" +
        String(since + n) + ",\"more\":" + ((since + n < end) ? "true" : "false") +
        ",\"live\":true,\"data\":{";
  // Channel B's fields ("ma2" ...) only once a second INA228 was seen.
  static const char *names[] = {"t",   "ma",   "peak", "min",  "v",    "mw",   "mah", "mwh",
                                "ma2", "peak2", "min2", "v2", "mw2", "mah2", "mwh2"};
  const int n_fields = store_has_b() ? 15 : 8;
  static MeterRec chunk[48];
  for (int f = 0; f < n_fields; f++) {
    buf += (f ? ",\"" : "\"");
    buf += names[f];
    buf += "\":[";
    uint32_t done = 0;
    while (done < n) {
      uint32_t got = store_copy(since + done, chunk, min<uint32_t>(48, n - done));
      if (!got) break;
      for (uint32_t i = 0; i < got; i++) {
        const MeterRec &r = chunk[i];
        if (done + i) buf += ',';
        switch (f) {
          case 0: send_num(buf, r.t, 2); break;
          case 1: send_num(buf, r.ma, 2); break;
          case 2: send_num(buf, r.peak, 1); break;
          case 3: send_num(buf, r.mn, 1); break;
          case 4: send_num(buf, r.v, 3); break;
          case 5: send_num(buf, r.ma * r.v, 1); break;
          case 6: send_num(buf, r.mah, 4); break;
          case 7: send_num(buf, r.mwh, 4); break;
          case 8: send_num(buf, r.ma2, 2); break;
          case 9: send_num(buf, r.peak2, 1); break;
          case 10: send_num(buf, r.mn2, 1); break;
          case 11: send_num(buf, r.v2, 3); break;
          case 12: send_num(buf, r.ma2 * r.v2, 1); break;
          case 13: send_num(buf, r.mah2, 4); break;
          case 14: send_num(buf, r.mwh2, 4); break;
        }
      }
      done += got;
      if (buf.length() > 1800) { server.sendContent(buf); buf = ""; }
    }
    buf += "]";
  }
  buf += "},\"marks\":[";
  static MeterMark marks[64];
  uint32_t nm = store_marks(marks, 64);
  for (uint32_t i = 0; i < nm; i++) {
    if (i) buf += ',';
    buf += "{\"t\":";
    send_num(buf, marks[i].t, 2);
    buf += ",\"label\":\"" + json_esc(marks[i].label) + "\"}";
  }
  buf += "],\"log\":[";
  static String lines[40];
  static float lt[40];
  uint32_t nl = store_log(lines, lt, 40);
  for (uint32_t i = 0; i < nl; i++) {
    if (i) buf += ',';
    buf += "[";
    send_num(buf, lt[i], 1);
    buf += ",\"" + json_esc(lines[i]) + "\"]";
  }
  String src = mode == Mode::STA ? WiFi.localIP().toString() : String("192.168.4.1");
  buf += "],\"status\":{\"source\":\"Bench Meter " + src +
         "\",\"connected\":true,\"receiving\":" + (end > 0 ? "true" : "false") +
         ",\"recording\":false,\"clock\":\"meter\","
         "\"channels\":" + String(store_has_b() ? 2 : 1) + ","
         "\"columns\":[\"t_s\",\"mA\",\"peak_mA\",\"V\",\"avg10_mA\",\"peak10_mA\",\"mAh\",\"min_mA\",\"mW\",\"mWh\"],"
         "\"caps\":{\"csv\":true,\"setup\":true,\"device\":true},\"info\":" +
         info_json() + "}}";
  server.sendContent(buf);
  server.sendContent("");
}

void handle_csv() {
  if (!auth()) return;
  uint32_t first, end;
  store_range(&first, &end);
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.sendHeader("Content-Disposition",
                    "attachment; filename=\"bench-meter-" + String(millis() / 1000) + ".csv\"");
  server.send(200, "text/csv", "");
  String buf = "# BuzzAir Bench Meter fw " + String(METER_FW) + "\n# info," +
               meter_info_kv() + "\nt_s,mA,peak_mA,min_mA,V,mW,mAh,mWh";
  const bool has_b = store_has_b();
  buf += has_b ? ",B_mA,B_peak_mA,B_min_mA,B_V,B_mW,B_mAh,B_mWh\n" : "\n";
  static MeterMark marks[64];
  uint32_t nm = store_marks(marks, 64);
  for (uint32_t i = 0; i < nm; i++)
    buf += "# mark," + String(marks[i].t, 2) + "," + String(marks[i].label) + "\n";
  static MeterRec chunk[48];
  uint32_t at = first;
  char line[220];
  while (at < end) {
    uint32_t got = store_copy(at, chunk, 48);
    if (!got) break;
    for (uint32_t i = 0; i < got; i++) {
      const MeterRec &r = chunk[i];
      snprintf(line, sizeof(line), "%.2f,%.2f,%.1f,%.1f,%.3f,%.1f,%.4f,%.4f", r.t,
               r.ma, r.peak, r.mn, r.v, r.ma * r.v, r.mah, r.mwh);
      buf += line;
      if (has_b) {
        if (isnan(r.ma2)) buf += ",,,,,,,";
        else {
          snprintf(line, sizeof(line), ",%.2f,%.1f,%.1f,%.3f,%.1f,%.4f,%.4f", r.ma2, r.peak2,
                   r.mn2, r.v2, r.ma2 * r.v2, r.mah2, r.mwh2);
          buf += line;
        }
      }
      buf += "\n";
    }
    at += got;
    if (buf.length() > 2000) { server.sendContent(buf); buf = ""; }
  }
  server.sendContent(buf);
  server.sendContent("");
}

void handle_cmd() {
  if (!auth() || !same_origin()) return;
  String c = json_str(server.arg("plain"), "c");
  if (c.length() != 1 || String("rfsqgi").indexOf(c[0]) < 0) {
    server.send(400, "application/json", "{\"error\":\"unknown command\"}");
    return;
  }
  store_queue_cmd(c[0]);
  server.send(200, "application/json", "{\"ok\":true}");
}

void handle_mark() {
  if (!auth() || !same_origin()) return;
  String label = json_str(server.arg("plain"), "label");
  label.replace(",", " ");
  float t = store_mark(label.c_str());
  String out = "{\"t\":";
  send_num(out, t, 2);
  out += ",\"label\":\"" + json_esc(label.length() ? label : String("mark")) + "\"}";
  server.send(200, "application/json", out);
}

void handle_save() {
  if (!auth() || !same_origin()) return;
  String ssid = server.arg("ssid");
  if (ssid.isEmpty()) ssid = server.arg("pick");
  if (ssid.isEmpty() || ssid.length() > 32 || server.arg("pass").length() > 63) {
    server.send(200, "text/html", html_wifi("Pick a network or type its name."));
    return;
  }
  prefs.putString("ssid", ssid);
  prefs.putString("pass", server.arg("pass"));
  if (server.hasArg("band")) prefs.putString("band", server.arg("band") == "any" ? "any" : "5g");
  prefs.putString("conpw", server.arg("console"));
  prefs.putString("wifi", "on");
  server.send(200, "text/html",
              page_head("Saved") + "<div class=card><h2>Saved.</h2><p>Restarting to join <b>" +
                  esc(ssid) + "</b>. Put your phone back on " + esc(ssid) +
                  ", wait about 20 seconds, then open:</p><a class='btn pri' href=\"http://" +
                  HOST + ".local/\">http://" + HOST +
                  ".local</a><p class=sub>If the meter's own network comes back, the join "
                  "failed: check the password.</p></div>" + page_end());
  delay(1500);
  ESP.restart();
}

void handle_forget() {
  if (!auth() || !same_origin()) return;
  prefs.remove("ssid");
  prefs.remove("pass");
  server.send(200, "text/html", page_head("Forgotten") +
              "<div class=card><h2>Network forgotten.</h2><p>Restarting on the meter's "
              "own network.</p></div>" + page_end());
  delay(1500);
  ESP.restart();
}

void handle_update_done() {
  if (!auth()) return;
  if (Update.hasError()) {
    busy = false;
    sampler_run = true;
    server.send(200, "text/html", html_update("Update failed: " + String(Update.errorString()) +
                                              ". The old firmware is still running."));
    return;
  }
  server.send(200, "text/html", page_head("Updated") +
              "<div class=card><h2>Installed.</h2><p>Restarting on the new firmware. "
              "Open the console again in about 15 seconds.</p><a class='btn pri' href=/>Console</a>"
              "</div>" + page_end());
  delay(1000);
  ESP.restart();
}

void handle_update_chunk() {
  HTTPUpload &up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    String pw = prefs.getString("conpw", "");
    if (pw.length() && !server.authenticate("buzzair", pw.c_str())) return;
    busy = true;
    sampler_run = false;
    meter_note("update: receiving %s", up.filename.c_str());
    Update.begin(UPDATE_SIZE_UNKNOWN);
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (Update.isRunning()) Update.write(up.buf, up.currentSize);
  } else if (up.status == UPLOAD_FILE_END) {
    if (Update.isRunning() && Update.end(true))
      meter_note("update: %u bytes ok, restarting", (unsigned)up.totalSize);
    else
      meter_note("update: failed (%s)", Update.errorString());
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    busy = false;
    sampler_run = true;
  }
}

void start_web() {
  if (web_up) return;
  const char *hdrs[] = {"Origin"};
  server.collectHeaders(hdrs, 1);
  server.on("/", HTTP_GET, []() {
    if (!auth()) return;
    server.sendHeader("Cache-Control", "no-store");
    server.send_P(200, "text/html", PAGE, PAGE_END - PAGE - 1);
  });
  server.on("/setup", HTTP_GET, []() { if (auth()) server.send(200, "text/html", html_setup()); });
  server.on("/wifi", HTTP_GET, []() {
    if (!auth()) return;
    if (network_list.isEmpty()) scan_networks();
    server.send(200, "text/html", html_wifi());
  });
  server.on("/scan", HTTP_GET, []() {
    if (!auth()) return;
    scan_networks();
    server.sendHeader("Location", "/wifi");
    server.send(302, "text/plain", "");
  });
  server.on("/save", HTTP_POST, handle_save);
  server.on("/forget", HTTP_POST, handle_forget);
  server.on("/update", HTTP_GET, []() { if (auth()) server.send(200, "text/html", html_update()); });
  server.on("/update", HTTP_POST, handle_update_done, handle_update_chunk);
  server.on("/api/data", HTTP_GET, handle_data);
  server.on("/api/csv", HTTP_GET, handle_csv);
  server.on("/api/cmd", HTTP_POST, handle_cmd);
  server.on("/api/mark", HTTP_POST, handle_mark);
  // Captive portal: on the meter's own network every other URL (the
  // phones' connectivity checks too) gets the welcome page.
  server.onNotFound([]() {
    if (mode == Mode::AP) server.send(200, "text/html", html_setup());
    else server.send(404, "text/plain", "not found");
  });
  server.begin();
  web_up = true;
}

void start_ota() {
  if (ota_up) return;
  String pw = prefs.getString("conpw", "");
  if (pw.isEmpty()) pw = prefs.getString("pass", "");
  ArduinoOTA.setHostname(HOST);
  ArduinoOTA.setMdnsEnabled(false);  // we run mDNS ourselves
  if (pw.length()) ArduinoOTA.setPassword(pw.c_str());
  ArduinoOTA.onStart([]() {
    busy = true;
    sampler_run = false;
    meter_note("ota: receiving update, readings paused");
  });
  ArduinoOTA.onEnd([]() { meter_note("ota: done, restarting"); });
  ArduinoOTA.onError([](ota_error_t e) {
    busy = false;
    sampler_run = true;
    meter_note("ota: failed (error %u), old firmware kept", (unsigned)e);
  });
  ArduinoOTA.begin();
  ota_up = true;
}

void start_mdns() {
  MDNS.end();
  if (MDNS.begin(HOST)) {
    MDNS.addService("http", "tcp", 80);
    MDNS.enableArduino(3232, prefs.getString("conpw", "").length() ||
                                 prefs.getString("pass", "").length());
  }
}

void make_ap_name() {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char name[28];
  snprintf(name, sizeof(name), "BuzzAir-Meter-%02X%02X%02X", mac[3], mac[4], mac[5]);
  ap_ssid = name;
}

void start_ap() {
  make_ap_name();
  WiFi.mode(WIFI_AP_STA);  // the station half scans and retries the saved network
  set_band();
  int ch = want_5g() ? 36 : 1;  // never the Hive's channel 11
  if (!WiFi.softAP(ap_ssid.c_str(), nullptr, ch)) {
    ch = 1;
    WiFi.softAP(ap_ssid.c_str(), nullptr, ch);
  }
  IPAddress ip = WiFi.softAPIP();
  dns.start(53, "*", ip);
  dns_up = true;
  mode = Mode::AP;
  mode_ms = retry_ms = millis();
  start_web();
  start_mdns();
  start_ota();
  meter_note("wifi: own network %s (ch %d), console http://%s", ap_ssid.c_str(), ch,
             ip.toString().c_str());
}

void start_join() {
  String ssid = prefs.getString("ssid", "");
  if (ssid.isEmpty()) { start_ap(); return; }
  WiFi.persistent(false);
  WiFi.setHostname(HOST);
  WiFi.mode(WIFI_STA);
  set_band();
  WiFi.begin(ssid.c_str(), prefs.getString("pass", "").c_str());
  mode = Mode::JOINING;
  mode_ms = millis();
  meter_note("wifi: joining \"%s\"%s", ssid.c_str(), want_5g() ? " (5 GHz only)" : "");
}

void stop_wifi() {
  if (dns_up) { dns.stop(); dns_up = false; }
  if (ota_up) { ArduinoOTA.end(); ota_up = false; }
  MDNS.end();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  mode = Mode::OFF;
}

void start_wifi() {
  if (prefs.getString("wifi", "on") == "off") {
    stop_wifi();
    meter_note("wifi: off (USB only). Send O to turn it on.");
    return;
  }
  start_join();
}

void tick() {
  int p = pending;
  if (p) {
    pending = 0;
    stop_wifi();
    if (p == 1) start_wifi();
    else meter_note("wifi: off, radio off");
  }
  switch (mode) {
    case Mode::JOINING:
      if (WiFi.status() == WL_CONNECTED) {
        mode = Mode::STA;
        WiFi.setSleep(false);  // power save adds ~100 ms to every reply
        start_web();
        start_mdns();
        start_ota();
        meter_note("wifi: on %s at http://%s (%s.local), %d dBm, ch %d",
                   WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), HOST,
                   (int)WiFi.RSSI(), (int)WiFi.channel());
      } else if (millis() - mode_ms > JOIN_TIMEOUT_MS) {
        meter_note("wifi: can't join \"%s\", starting the meter's own network",
                   prefs.getString("ssid", "").c_str());
        WiFi.disconnect();
        start_ap();
      }
      break;
    case Mode::AP:
      // Nobody on our network: try the saved one again now and then.
      if (prefs.getString("ssid", "").length() && WiFi.softAPgetStationNum() == 0 &&
          millis() - retry_ms > RETRY_EVERY_MS) {
        retry_ms = millis();
        stop_wifi();
        start_join();
      }
      break;
    default:
      break;
  }
}

void net_task(void *) {
  start_wifi();
  for (;;) {
    tick();
    if (web_up && mode != Mode::OFF) server.handleClient();
    if (dns_up) dns.processNextRequest();
    if (ota_up) ArduinoOTA.handle();
    vTaskDelay(pdMS_TO_TICKS(2));
  }
}

}  // namespace

void net_begin() {
  prefs.begin("meter", false);
  prefs.remove("ota");  // fw 2.1's setting, replaced by "wifi"
  xTaskCreate(net_task, "meter_net", 8192, nullptr, 1, nullptr);
}

bool net_busy() { return busy; }

bool net_command(int c) {
  if (c == 'O') {
    prefs.putString("wifi", "on");
    pending = 1;
    return true;
  }
  if (c == 'o') {
    prefs.putString("wifi", "off");
    pending = 2;
    return true;
  }
  if (c == 'X') {
    prefs.remove("ssid");
    prefs.remove("pass");
    prefs.remove("conpw");
    meter_note("wifi: network and console password forgotten");
    pending = 1;
    return true;
  }
  if (c == 'W') {
    Serial.setTimeout(1000);
    String line = Serial.readStringUntil('\n');
    line.trim();
    int tab = line.indexOf('\t');
    String ssid = tab < 0 ? line : line.substring(0, tab);
    String pass = tab < 0 ? "" : line.substring(tab + 1);
    if (ssid.isEmpty() || ssid.length() > 32 || pass.length() > 63) {
      meter_note("wifi: bad network line; send W<ssid><TAB><password>");
      return true;
    }
    prefs.putString("ssid", ssid);
    prefs.putString("pass", pass);
    prefs.putString("wifi", "on");
    meter_note("wifi: network \"%s\" saved", ssid.c_str());
    pending = 1;
    return true;
  }
  return false;
}

String net_info() {
  String s = "wifi=";
  Mode m = mode;
  if (m == Mode::OFF) s += "off";
  else if (m == Mode::JOINING) s += "joining";
  else if (m == Mode::AP) s += "ap,ip=192.168.4.1,ap_name=" + ap_ssid +
                              ",clients=" + String(WiFi.softAPgetStationNum());
  else {
    s += "on,ip=" + WiFi.localIP().toString() + ",rssi=" + String(WiFi.RSSI()) +
         ",band=" + (WiFi.channel() > 14 ? "5G" : "2.4G");
  }
  String net = prefs.getString("ssid", "");
  net.replace(",", " ");
  s += ",net=" + net + ",host=" + HOST + ".local";
  return s;
}
