# TinyMFP

**Two USB devices. One network multifunction printer.**

TinyMFP is an ESP32-P4 project that aims to bring a USB printer and a separate
flatbed scanner together on the local network. The idea is to keep using both
devices without leaving a computer running to share them.

## Device support

| Device | Function | Status |
| --- | --- | --- |
| Samsung CLP-365 | Color laser printing | Tested from macOS via AirPrint |
| Canon CanoScan LiDE 70 | Flatbed scanning | Planned |

Development focuses on these two models. Compatibility with other devices is unknown.

## How printing works

A Mac sends an AirPrint job to the Guition ESP32-P4 board. The firmware converts
the Apple Raster data into QPDL, the format the Samsung printer understands,
and sends it over USB. No Samsung driver is needed on the Mac.

The board's touchscreen and web interface show printer status and estimated
toner levels. The firmware also reports conditions such as an open cover or
an empty paper tray to AirPrint clients.

## Availability

This repository currently contains only the project overview. The printing
features described above work on the development prototype. Firmware and
setup instructions have yet to be published.
