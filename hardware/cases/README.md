# 3D-printed cases

One folder per case. Each has the STLs to print, its source (build script
or OpenSCAD file), a README and, except for Hive, a 3D viewer to open in a
browser.

| Folder | Case for | Status |
| --- | --- | --- |
| [`controller-s3-led/`](controller-s3-led/) | Controller 1: ESP32-S3 SuperMini, 16 mm push button, LED strip, battery holder | printed |
| [`controller-c3-bff/`](controller-c3-bff/) | Controller 2: XIAO ESP32C3 under an Adafruit IoT Button BFF | cap, tray and boards fit; radio strength in the case not measured yet |
| [`controller-s3-solo/`](controller-s3-solo/) | Controller 3: ESP32-S3 SuperMini by itself, printed button on its BOOT button, 14 LEDs in a ring under the lid; shares the grip with controller 2 | v5 cap and ring, tray v8 with a softer spring, both printed; fit with a real board not confirmed yet |
| [`controller-c3-plug/`](controller-c3-plug/) | Controller 4: XIAO ESP32C3 upright at the bottom of the grip, USB-C out of the bottom for a drop-in charger, 16 mm push button and 14 LEDs in a cap that unplugs | v1, drawn only |
| [`controller-tray/`](controller-tray/) | Tray that holds ten controllers, for games and charging | v1, printed |
| [`hive/`](hive/) | BuzzAirHive and Bridge (XIAO ESP32C3) | dual case v4 current |
| [`buzztouch/`](buzztouch/) | BuzzTouch: 3.5" touch screen, FireBeetle 2 C5 | v11 |
| [`airmeter/`](airmeter/) | AirMeter, one channel | v9, printed |
| [`airmeter2/`](airmeter2/) | AirMeter 2, two channels | v1, printed |
| [`tools/`](tools/) | Printed tools for putting the cases together | |

Each folder holds only what is needed to print and change that case, so a
part used by both controllers (the plain grip) is in both. New versions replace
the old file; git keeps the history. The slicing and print scripts are not
in this repo.
