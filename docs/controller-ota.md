# Controller firmware updates over ESP-NOW (Hive 0.18.0, controllers 0.18.0)

Stage 3 of firmware updates (Bridge: 0.10.0, Hive: 0.17.0). Controllers have no Wi-Fi uplink, so the Hive carries the image to them by radio. One broadcast reaches every controller at once, so all of them update in parallel.

## How it works

1. **Staging.** The new `controller_s3` image goes to the Hive as `ota_begin` with `"for":"controller"`, then `ota_data` / `ota_end` (same lines as a Hive update, see `buzzair-hive.md`). The Hive checks size, chip, the `BuzzAirImage:controller/s3;` marker and the SHA-256, and keeps it in its spare app slot without installing it. `status` shows `ota.staged` (bytes). Any Hive update replaces it.
2. **Carousel.** `{"buzzair":"ota_ctl","action":"start"}` (optionally `"only":"AA:BB:CC:DD:EE:FF"`) broadcasts `OtaBegin` (repeated every 2 s so a late controller joins), then the image as numbered `OtaData` chunks of 224 bytes, one every 8 ms (about 40 s for the 976 KB image).
3. **Repairs.** Each controller broadcasts an `OtaStatus` about once a second: how many chunks it has and a bitmap of the next 128 it lacks. The Hive resends the union of what anyone lacks, round and round, until all report ready. Up to 3 whole passes if nobody answers.
4. **Verify.** A controller that has every chunk hashes the whole slot and checks the SHA-256 from the manifest, the chip id and the board marker. Only then does it report ready.
5. **Activate.** `{"buzzair":"ota_ctl","action":"activate"}` tells every ready controller to install and restart (sent 3 times). New firmware is on trial for 60 s; three crashes in that minute and the controller goes back to the old image (NVS namespace `cota`).
6. `{"buzzair":"ota_ctl","action":"abort"}` stops everything; `"status"` (and the normal `status`) shows `ota_ctl`: state, chunks sent, pass, and each controller's state, chunks received and error.

## Safety

- Nothing runs during a round: a controller ignores updates unless idle (game state IDLE, no test or soak), and the Hive stops sending while a round, window or test is on and picks up again afterward. `start` and `activate` are refused during a round.
- A controller below 3.7 V (when it has a battery reading) refuses and reports `battery`.
- Chunks are written straight to the spare slot in any order (sectors are erased as first needed); nothing is installed until activate, so a half-received image does nothing.
- A Hive image cannot be staged as a controller image: its marker text is built at run time so it is not in the Hive's own binary.

## Packets

`lib/common/packet.h`, "Controller firmware updates": `OtaBegin`, `OtaData`, `OtaStatus`, `OtaSession` (activate / abort). Older controllers ignore all of them.

## Tests (`tools/bridge_bench/controller_ota.py`, Dec 13)

Hive #48 on USB, controllers #1 and #2, 0.18.0 and 0.18.1 images and a crash-at-start image (`PLATFORMIO_BUILD_FLAGS=-DBUZZAIR_TEST_CRASH`). Everyone updates (4,358 chunks, about 4,600 sent with repairs, both verified and installed); only one controller when `only` is given; a round mid-update pauses sending completely, refuses activate, and the update finishes after; abort and restart; wrong checksum refused; start refused during a round and with nothing staged; a Hive update clears the staged image; a crash image rolls back after three crashes; a restart during the trial minute does not roll back.

### Nine controllers at once (Dec 13)

Controllers #1, 2, 3, 5, 6, 7, 10, 15 and 16 (the ones on this laptop's USB; #4, 8 and 11-14 were not attached and stay on old firmware, which ignores all this). One staged image, one carousel: 4,358 chunks, 5,041 sent with repairs (about 16 %), all nine verified and installed, versions 0.18.0 to 0.18.1 on every one. A round opened mid-update stopped all sending (738 chunks before and after), the update finished when the round ended, and all nine went back to 0.18.0. A crash-at-start image rolled one controller back after three crashes.

## BuzzLight, the LED strip (Hive and strip 0.20.0, Bridge 0.16.0)

BuzzLight (`docs/buzzlight.md`) uses the same carousel and receiver. Stage its image with `"for":"buzzlight"`, start with `"target":"buzzlight"`, then `activate`. Bench (Dec 14, Hive #48, the MLED-1 strip): kinds refused both ways and a start for the wrong kind refused; 0.20.0 to 0.20.1 over the radio (staged through the Bridge, 4,484 chunks, 12,374 sent with repairs, ready, installed, still there after the trial minute); a crash-at-start image ran, BuzzLight went silent for about 10 s, and it rolled back to 0.20.1 after three crashes. Found on the way: `WiFi.macAddress()` returned zeros on the strip, so it ignored its own update; the receiver now gets the MAC with `esp_read_mac`.

## BuzzTouch, the touch screen (Hive 1.2.0, BuzzTouch 0.2.0, Bridge 1.2.0)

BuzzTouch (`docs/buzztouch.md`) uses the same carousel and receiver, addressed to the host MAC the Hive knows from BuzzTouch's hellos. Stage with `"for":"buzztouch"` (the Hive checks chip ESP32-C5 and marker `BuzzAirImage:buzztouch/esp32c5;`), start with `"target":"buzztouch"` (refused if no BuzzTouch has said hello in the last 5 s), then `activate`. Not tried on the board yet.

## From the console (Bridge 0.13.0)

The Bridge tab's Updates card has **Update controllers**. After **Check for updates** it lists each controller's version (a `(USB)` mark means older than 0.18.0: flash it over USB once; `↑` means a newer stable image exists). Two taps start it: the page downloads the `controller/s3` image, sends it to the Hive through the Bridge (`/hive-ota/begin?...&for=controller`, `/data`, `/end`, about 100 s over the wire), starts the carousel, shows each controller's progress, and activates when every controller that answered has the whole image and has checked it. **Stop** aborts; controllers keep their old firmware. If exactly one controller needs the update, only that one is addressed. The page asks the phone to keep the screen on.

## Not done yet

Every controller needs one USB flash with 0.18.0 first. The button itself has not been clicked in a browser (the Chrome extension was not connected); a script drove the same Bridge endpoints and `/send` commands.
