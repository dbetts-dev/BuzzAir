#pragma once
// AirBuzz secrets — TEMPLATE. Copy to secrets.h (gitignored) and fill in.
// Never put real values in this file or in config.h.
//   copy lib\common\secrets.example.h lib\common\secrets.h
// Any line you leave out falls back to the placeholder in config.h.

// Wi-Fi the host joins (host_single, host_b). Must be 2.4 GHz.
#define AIRBUZZ_WIFI_SSID "YOUR_VENUE_SSID"
#define AIRBUZZ_WIFI_PASSWORD "YOUR_VENUE_PASSWORD"

// Password for the host's fallback AP (AirBuzz-XXXX). 8-63 characters.
#define AIRBUZZ_AP_PASSWORD "airbuzz123"

// REST/WS API token, sent by clients as X-AirBuzz-Token.
#define AIRBUZZ_API_TOKEN "changeme"
