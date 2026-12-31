# Firmware architecture

TinyMFP accepts a single active document. The clients hold additional
jobs. The board converts the entire document before releasing any of it
to the printer. This keeps incomplete network uploads and storage failures
from starting a partial print.

```text
AirPrint client
  └─ IPP over HTTP, port 631
       ├─ Get-Printer-Attributes ◄── cached USB and toner status
       └─ Apple Raster rows
            └─ color separation → halftoning → JBIG bands → QPDL
                 └─ 12 MiB memory spool + optional microSD overflow
                      ├─ simulation → metrics
                      └─ print → readiness check → USB writer → Samsung
```

## Task boundaries

| Area | Source | Responsibility |
| --- | --- | --- |
| USB host | [main.c](../main/main.c) | Discovery, control transfers, hotplug and host event handling |
| Network | [network.c](../main/network.c) | Wi-Fi, authenticated HTTPS controls, settings, OTA |
| Print service | [printer.c](../main/printer.c), [ipp.c](../main/ipp.c) | Discovery, HTTP framing, IPP operations, job ownership |
| Rendering | [qpdl.c](../main/qpdl.c), [band.c](../main/band.c) | Raster conversion, plane ordering and compression |
| Spooling | [output.c](../main/output.c), [spill.c](../main/spill.c) | Queue modes, buffering, prefix insertion and storage checks |
| Delivery | [wake.c](../main/wake.c), [usb_print.c](../main/usb_print.c) | Readiness, persistent printer interface and bulk transfers |
| Feedback | [toner.c](../main/toner.c), [engine.c](../main/engine.c) | Supplies, machine state and job correlation |
| Local controls | [display.c](../main/display.c), [panel_ui.c](../main/panel_ui.c), [touch.c](../main/touch.c) | LVGL rendering, brightness and touch input |

## Job lifetime

The IPP service accepts Print-Job and Create-Job followed by Send-Document.
A worker releases the jobs mutex during conversion and USB work, so a
second request can query progress or cancel. The last cancellation check
and the transition to committed output happen under the same mutex. After
commit the writer finishes the stream even if a client disconnects.

The USB host task services completion callbacks while the writer waits.
An unplug invalidates the target generation. A replacement device must
never receive data queued for the old connection. The engine tracker can
continue observing a job after IPP completion.

## Control plane

The HTTPS dashboard uses a display PIN. Its handlers check queue state
before changing settings, updating firmware or restarting. The OTA tool
uses a pinned certificate and a separate local key. See [certificate storage and rotation](https.md).
Normal builds omit
autonomous sample authorization unless a separate sample key exists.
The print service itself has no PIN or transport encryption.

## Protocol notes

- [IPP and Apple Raster](technical/apple-raster.md)
- [QPDL and JBIG](technical/qpdl.md)
- [Color management](technical/color-management.md)
- [USB transport and counters](technical/samsung-usb.md)
- [Printer states and job completion](technical/samsung-status.md)
- [Wake-up timing](technical/samsung-wakeup.md)
