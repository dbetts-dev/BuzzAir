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

## Not done yet

The Bridge and console do not drive this yet (stage 3c): staging and `ota_ctl` are USB/serial lines for now. Every controller needs one USB flash with 0.18.0 first. Tested on two controllers only.
