# Samsung USB transport and counters

These notes describe observations on a CLP-365 with USB ID `04e8:331a`.
The [interface selector](../../main/output.c) requires an unambiguous
printer-class interface at alternate setting zero, subclass 1, protocol 1
or 2, with a bulk OUT endpoint. The tested printer exposed OUT `0x02`
and IN `0x81`. Endpoint addresses come from the descriptors.

## Why keep the interface open?

Reopening a bulk pipe can leave the host and printer out of step on the
USB data toggle. The [USB model](../../tests/usb_pipe.c) reproduces a
missing first 512-byte packet after a reopen. Keeping the pipe open
preserves the full stream in that model. This is a plausible mechanism
for missing output, not proof of the cause of every failed print.

The [writer](../../main/usb_print.c) keeps the interface across jobs.
Tests cover short writes, late callbacks, timeout, removal, reconnection
and continuity across a bulk IN read.

## Control transfers

| Request | Data used by TinyMFP |
| --- | --- |
| Printer class `0xa1 / 0x01` | One byte of port status |
| Samsung `0xc1 / 0x02` | Status prefix and toner estimates |
| Samsung `0xc1 / 0x05` | Recent printer job table |

The [host](../../main/main.c) checks the device identity and a 64-byte
endpoint-zero packet size. It reserves whole packets for DMA while
preserving the requested transfer length on the wire.

## Lifetime page counts

The dashboard uses a separate AMPV exchange when supported. The first
step obtains the length and the second obtains the report. The
[parser](../../main/ampv.c) extracts only `DevTotalMonoCount` and
`DevTotalColorCount` from the count section. These values belong to the
printer. The dashboard's pages-sent counter covers the current board boot.

The manual query requires an idle, paused queue, ready or standby status
and a quiet interval after the last transfer. It does not print a report.
