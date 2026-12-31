# Troubleshooting

## The Mac cannot find TinyMFP

Check the Wi-Fi state on the display. The setup network is for configuration.
After setup, put the Mac and board on the same local network and check
that Bonjour traffic can pass between them. Open the displayed address.
If the initial connection fails, the board can return to setup mode.
After a successful connection it retries the saved network on outages.

## The printer appears but jobs stay queued

Check the touchscreen for a paused queue, open cover or empty tray.
Check other clients for waiting jobs before enabling the queue. A software
restart pauses printing even if automatic startup is saved. The Mac can
retain a previous status briefly. A second job may wait on the client
while TinyMFP handles the first.

## USB transfer completed but no paper appeared

Check the tray, both covers and warning lights. Wait for the printer to
resume after correcting the problem. Resending immediately can produce a
duplicate. The USB value `0x98` alone cannot distinguish sleep, printing
and an open cover. See [printer wake-up](technical/samsung-wakeup.md).

## Toner levels are missing

Wait until the queue is free, then try **Read toner levels** while paused.
An open cover, stale reading or invalid percentage can suppress all four
estimates. **Unverified** identifies an unconfirmed status interpretation.
See [Samsung status](technical/samsung-status.md).

## A large job fails

Check the microSD counters in **Diagnostics**. The limit applies to the
converted QPDL stream. A small PDF with photographs can exceed 12 MiB
after conversion. Use a FAT32 card with free space, or split the document.
The total converted job limit is 64 MiB even with a card.

## The dashboard rejects an update

Use a locally built TinyMFP 2.x image for this board. A prototype updater
checks a different internal project name. Renaming the file cannot change
it. For command-line updates, check that the [current certificate](https.md#command-line-ota)
is pinned and that the OTA key matches the running firmware. Check the running version before retrying.
