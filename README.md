# TinyMFP

**Two USB devices. One network multifunction printer.**

TinyMFP aims to turn a Samsung CLP-365 USB printer and a Canon CanoScan
LiDE 70 flatbed scanner into a single multifunction device on your local
network, without keeping a computer running to share them.

## Device support

| Device | Function | Status |
| --- | --- | --- |
| Samsung CLP-365 | Color laser printing | Tested from macOS via AirPrint |
| Canon CanoScan LiDE 70 | Flatbed scanning | Planned |

Printing supports single-sided A4 in color or grayscale at 300 or 600 dpi,
one job at a time. Other printer and scanner models are untested.

## How printing works

A Mac sends an AirPrint job to TinyMFP. The firmware converts
the Apple Raster data into QPDL, the format the Samsung printer understands,
and sends it over USB. No Samsung driver is needed on the Mac.

The touchscreen and web interface show printer status and estimated
toner levels. The firmware also reports conditions such as an open cover or
an empty paper tray to AirPrint clients.

The dashboard and touchscreen default to English. You can switch both
to Italian from the dashboard.

## Hardware and installation

The tested board is the Guition JC4880P443C_I_W with an ESP32-P4 and
an ESP32-C6 for Wi-Fi. Other boards are untested.

TinyMFP is distributed as source code. Build the firmware locally with
ESP-IDF. Before flashing a new board, check the
[bootloader and partition requirements](docs/getting-started.md#before-installing).

## Documentation

- [Hardware and connections](docs/hardware.md)
- [Build from source and check installation limits](docs/getting-started.md)
- [Connect to Wi-Fi, print and update TinyMFP](docs/user-guide.md)
- [HTTPS certificates and renewal](docs/https.md)
- [Troubleshooting](docs/troubleshooting.md)
- [Firmware architecture](docs/architecture.md) · [Printer protocol and reverse engineering](docs/architecture.md#protocol-notes)
- [Development and testing](docs/development.md) · [Contributing](CONTRIBUTING.md)

## License

TinyMFP is licensed under the [GNU General Public License, version 3](LICENSE)
(GPL-3.0-only). See [licensing notes](LICENSING.md) for third-party notices
and license compatibility.
