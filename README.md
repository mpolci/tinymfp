# TinyMFP

**Two USB devices. One network multifunction printer.**

TinyMFP aims to turn a Samsung CLP-365 USB printer and a Canon CanoScan
LiDE 70 flatbed scanner into a single multifunction device on your local
network, without keeping a computer running to share them.

The prototype already prints from a Mac via AirPrint. Network scanning is planned.

## Device support

| Device | Function | Status |
| --- | --- | --- |
| Samsung CLP-365 | Color laser printing | Tested from macOS via AirPrint |
| Canon CanoScan LiDE 70 | Flatbed scanning | Planned |

Development focuses on these two models. Compatibility with other devices is unknown.

## How printing works

A Mac sends an AirPrint job to TinyMFP. The firmware converts
the Apple Raster data into QPDL, the format the Samsung printer understands,
and sends it over USB. No Samsung driver is needed on the Mac.

The touchscreen and web interface show printer status and estimated
toner levels. The firmware also reports conditions such as an open cover or
an empty paper tray to AirPrint clients.

## Current hardware

The prototype runs on a Guition JC4880P443C_I_W board with an ESP32-P4
and an ESP32-C6 for Wi-Fi. This is the only board tested so far.

## Building from source

[Version 2.7.0](CHANGELOG.md) is the first planned public release.
TinyMFP releases contain source code only. Build the firmware locally with
ESP-IDF for both the initial USB installation and subsequent OTA updates.
See [Build TinyMFP from source](docs/getting-started.md) for setup and installation limits.

## License

TinyMFP is licensed under the [GNU General Public License, version 3](LICENSE)
(GPL-3.0-only). See [licensing notes](LICENSING.md) for third-party notices
and license compatibility.
