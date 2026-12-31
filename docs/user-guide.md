# Using TinyMFP

This guide assumes TinyMFP is already installed. For a new board, read
[Hardware](hardware.md) and [Build TinyMFP from source](getting-started.md)
first. These instructions describe the 2.7.0 interface.

## Connect to Wi-Fi

1. When the display shows the **TinyMFP** setup network, join it using the
   Wi-Fi password shown on the touchscreen.
2. Open the address on the display, normally `https://192.168.4.1` during
   setup. Compare the browser certificate fingerprint with
   **HTTPS / SHA-256** on the [touchscreen](https.md#verify-the-board).
3. Sign in with the eight-digit **Web PIN** on the display. This is separate
   from the Wi-Fi password.
4. Under **Set up Wi-Fi**, enter the name and password of your 2.4 GHz WPA2
   network. Select **Save and restart**.
5. Rejoin that network and open `https://tinymfp.local`. Use the new PIN.

The dashboard controls the printer. AirPrint uses a separate, unauthenticated
IPP service. Keep the board on a trusted local network. Anyone who can reach
the print queue can submit a job while printing is enabled.

## Choose a language

English is the default. Pause printing, wait for the queue to become idle,
then open **Language / Lingua** on the dashboard. Select **Italiano · Restart**
and confirm. To switch back, choose **English · Riavvia**. The board saves
the choice, restarts and applies it to both interfaces. Reload the page
and sign in again.

## Print from a Mac

1. Connect the Samsung and check for pending jobs on your computers.
2. In **Printers & Scanners**, add **TinyMFP (Samsung CLP-365)** using AirPrint.
3. Choose a queue mode on the dashboard. For a first test, select
   **Allow one job** and send a single A4 page within two minutes.
4. Select the printer in the print dialog. Choose color or grayscale,
   single-sided A4. Check the output tray before sending another copy.

| Control | Effect |
| --- | --- |
| Allow one job | Accept the next network job within 120 seconds, even if another device submits it. |
| Enable for this session | Accept consecutive jobs, one at a time, until paused or restarted. |
| Pause printing | Close the current session to new print jobs. Leave the saved startup setting unchanged. |
| Cancel job | Cancel while the button is available, before the document is committed to USB. |

The progress bar tracks conversion. **USB transfer complete** means that
data reached the printer. **Samsung job completed** means the firmware also
observed a matching completion sequence. Neither measures paper delivery.

## Touchscreen and startup

Hold the center button for two seconds to enable or pause printing. A touch
on a dark display wakes it first. Hold the diagnostics area for one second
to switch views. While paused, double-tap the indicated area to request
a printer wake-up.

Under **Startup and display**, choose whether a cold power-up should enable
printing. Automatic startup requires a recognized printer in a suitable
state. Software restarts and OTA updates leave the queue paused. The
default display dims from 40% to 7% after 90 seconds. It turns off after
five minutes of inactivity only if touched at least once since startup.
Set the timeout to zero to keep it on.

## Check supplies and counters

The dashboard refreshes toner estimates when the queue is free. Pause
printing for a manual reading. **Samsung page counters** reads the printer's
own monochrome and color counters without printing a report. Allow two
minutes after a transfer. The printer must be ready or in standby.

## Manage HTTPS

Open **HTTPS certificate** to download the public certificate, generate a
new identity or upload a matching certificate and key. Follow the
[verification and trial instructions](https.md) before restarting.

## Update an existing TinyMFP installation

Rebuild from source with the original board credentials. Pause printing,
open **Update firmware**, select your local `build/tinymfp.bin` and confirm.
Keep power connected. After restart check the version and OTA slot, reload
the page and sign in. This only updates the P4 application. The earlier
prototype requires a [separate migration](getting-started.md#before-installing).
