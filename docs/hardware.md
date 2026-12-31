# Hardware used on the bench

TinyMFP currently connects a Samsung CLP-365 to the local network.
The Canon CanoScan LiDE 70 is a future target. No scanner driver ships
with this version.

```text
Mac  ── AirPrint over Wi-Fi ──►  TinyMFP  ── USB host ──►  powered hub  ──►  CLP-365
                                    │
                              touchscreen
```

| Part | Tested configuration |
| --- | --- |
| Controller | Guition JC4880P443C_I_W, ESP32-P4, 32 MiB PSRAM, 16 MiB flash |
| Network | Onboard ESP32-C6 over SDIO, 2.4 GHz WPA2 network |
| Local controls | 480 × 800 display, ST7701 initialization, GT911 touch |
| Hub | Powered VIA Labs hub, USB 2.0 ID `2109:2813` |
| Printer | Samsung CLP-365, USB ID `04e8:331a` |
| Optional storage | FAT32 microSD for large print jobs |

## Connections

The two USB-C ports have different roles. The full-speed port is for
programming and console access. The high-speed port runs the USB host.
On this board revision the ports share the 5 V supply. The prototype
used one power source at a time, with the computer disconnected before
attaching the powered hub. The hub supplied the board while carrying USB
data. Check the power arrangement for your specific board and hub.

The printer connects to a downstream USB-A port on the hub and uses its
own mains supply. The firmware checks the printer ID and interface before
selecting a bulk output endpoint. No other printer is currently supported.

## Storage

The first 12 MiB of converted print data fit in memory. An optional card
raises the total limit to 64 MiB. Insert the card with the board powered
off. TinyMFP opens a temporary file only when needed and never formats
the card. The file may contain document data. A power loss or cleanup
failure can leave it on the card.

## Porting to a different board

Check USB host routing, power, available PSRAM, flash partitions and
bootloader settings before changing the build target. The current display,
touch controller and SDIO assignments are board-specific. Wi-Fi uses
SDMMC slot 1 and the card uses slot 0. See the [architecture](architecture.md)
and [installation limits](getting-started.md#before-installing).
