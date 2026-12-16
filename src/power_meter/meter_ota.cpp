// Power meter OTA: Wi-Fi is OFF unless turned on with 'O' (remembered
// across restarts), so the meter normally has no radio at all.
//
// When on, the meter joins the saved network and answers ArduinoOTA as
// "buzzair-meter" (espota, `pio run -e power_meter_c5_ota -t upload`).
// The C5 is held to the 5 GHz band, so it can't crowd the Hive's 2.4 GHz
// ESP-NOW channel. The S3/C3 meters only have 2.4 GHz: keep OTA off on
// those while measuring.
//
// Serial commands (also sent by tools/power_console.py):
//   W<ssid>\t<password>\n  save the network (NVS, namespace "meter")
//   O                      OTA on: join Wi-Fi now and at every boot
//   o                      OTA off: drop Wi-Fi, radio off
// The OTA password is the Wi-Fi password, so only someone who knows the
// network's password can push firmware. During an update the readings
// pause; the board restarts on the new firmware when it is done.

#include "meter_ota.h"

#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>

extern volatile bool sampler_run;

static Preferences prefs;
static bool ota_on = false;       // wanted (saved)
static bool ota_started = false;  // ArduinoOTA.begin() done for this link
static bool busy = false;
static uint32_t last_try_ms = 0;
static wl_status_t last_status = WL_IDLE_STATUS;
static const char *HOST = "buzzair-meter";

static void wifi_start() {
  String ssid = prefs.getString("ssid", "");
  String pass = prefs.getString("pass", "");
  if (ssid.isEmpty()) {
    Serial.println("# ota: no network saved. Send W<ssid><TAB><password> "
                   "(the Power Console has a form for it).");
    return;
  }
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
#if defined(SOC_WIFI_SUPPORT_5G) && SOC_WIFI_SUPPORT_5G && \
    ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 4, 2)
  WiFi.setBandMode(WIFI_BAND_MODE_5G_ONLY);
#else
  Serial.println("# ota: this chip has 2.4 GHz only; it may share the "
                 "Hive's band while Wi-Fi is on");
#endif
  WiFi.setHostname(HOST);
  WiFi.begin(ssid.c_str(), pass.c_str());
  last_try_ms = millis();
  Serial.printf("# ota: joining \"%s\"\n", ssid.c_str());
}

static void wifi_stop() {
  if (ota_started) {
    ArduinoOTA.end();
    MDNS.end();
    ota_started = false;
  }
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  last_status = WL_IDLE_STATUS;
}

static void ota_begin() {
  ArduinoOTA.setHostname(HOST);
  ArduinoOTA.setPassword(prefs.getString("pass", "").c_str());
  ArduinoOTA.setMdnsEnabled(true);
  ArduinoOTA.onStart([]() {
    busy = true;
    sampler_run = false;  // nothing else on the bus while flashing
    Serial.println("# ota: receiving update, readings paused");
  });
  ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
    static unsigned last = 0;
    unsigned pct = total ? done * 100 / total : 0;
    if (pct / 10 != last / 10) Serial.printf("# ota: %u%%\n", pct);
    last = pct;
  });
  ArduinoOTA.onEnd([]() {
    Serial.println("# ota: done, restarting on the new firmware");
  });
  ArduinoOTA.onError([](ota_error_t e) {
    busy = false;
    sampler_run = true;
    Serial.printf("# ota: failed (error %u), old firmware kept\n", (unsigned)e);
  });
  ArduinoOTA.begin();
  ota_started = true;
}

void meter_ota_setup() {
  prefs.begin("meter", false);
  ota_on = prefs.getBool("ota", false);
  if (ota_on) wifi_start();
}

void meter_ota_loop() {
  if (!ota_on || WiFi.getMode() == WIFI_OFF) return;
  wl_status_t st = WiFi.status();
  if (st != last_status) {
    last_status = st;
    if (st == WL_CONNECTED) {
      Serial.printf("# ota: on, %s at %s, %d dBm, ch %d\n", HOST,
                    WiFi.localIP().toString().c_str(), (int)WiFi.RSSI(),
                    (int)WiFi.channel());
      if (!ota_started) ota_begin();
    } else if (st == WL_CONNECT_FAILED || st == WL_NO_SSID_AVAIL) {
      Serial.printf("# ota: can't join (status %d)\n", (int)st);
    }
  }
  if (st != WL_CONNECTED && millis() - last_try_ms > 30000) {
    last_try_ms = millis();
    Serial.printf("# ota: can't join \"%s\" yet (status %d), retrying\n",
                  prefs.getString("ssid", "").c_str(), (int)st);
    WiFi.reconnect();
  }
  if (ota_started) ArduinoOTA.handle();
}

bool meter_ota_command(int c) {
  if (c == 'O') {
    if (prefs.getString("ssid", "").isEmpty()) {
      Serial.println("# ota: no network saved, OTA stays off. Send "
                     "W<ssid><TAB><password> first.");
      return true;
    }
    ota_on = true;
    prefs.putBool("ota", true);
    if (WiFi.getMode() == WIFI_OFF) wifi_start();
    return true;
  }
  if (c == 'o') {
    ota_on = false;
    prefs.putBool("ota", false);
    wifi_stop();
    Serial.println("# ota: off, radio off");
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
      Serial.println("# ota: bad network line; send W<ssid><TAB><password>");
      return true;
    }
    prefs.putString("ssid", ssid);
    prefs.putString("pass", pass);
    Serial.printf("# ota: network \"%s\" saved\n", ssid.c_str());
    if (ota_on) {
      wifi_stop();
      wifi_start();
    }
    return true;
  }
  return false;
}

String meter_ota_info() {
  String s = "ota=";
  s += ota_on ? "on" : "off";
  s += ",wifi=";
  if (!ota_on) {
    s += "off";
  } else if (WiFi.status() == WL_CONNECTED) {
    s += WiFi.localIP().toString();
    s += ",rssi=" + String(WiFi.RSSI());
    s += ",band=";
    s += WiFi.channel() > 14 ? "5G" : "2.4G";
  } else {
    s += "joining";
  }
  s += ",net=" + prefs.getString("ssid", "");
  return s;
}

bool meter_ota_busy() { return busy; }
