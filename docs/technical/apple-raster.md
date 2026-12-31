# IPP and Apple Raster

Bonjour advertises `_ipp._tcp` with the universal subtype and
`rp=ipp/print`. The client renders the document to `image/urf`.
TinyMFP has no PDF interpreter. Its two endpoints share a decoder.

| Resource | Purpose |
| --- | --- |
| `/ipp/print` | Physical printer, subject to queue mode and device state |
| `/ipp/simulate` | Exercise conversion without writing to USB |

## Accepted raster input

[The decoder](../../main/ipp.c) reads the eight-byte signature
`UNIRAST\0` and a big-endian page count. Zero and 0xffffffff denote an
unspecified count. A specific count must match the decoded pages.
There must be at least one page and at most 1,000.

Each page starts with a 32-byte header. Width, height and resolution
start at offsets 12, 16 and 20. The accepted formats are 8-bit grayscale
and 24-bit sRGB. Dimensions must be close to portrait A4 at 300 or 600
dpi. For example, the test fixtures use 2480 × 3507 and 4960 × 7015.

Each row starts with the number of additional copies of that row. A run
control byte below 128 repeats one pixel `n + 1` times. Values above 128
copy `257 - n` literal pixels. A value of 128 fills the rest of the line
with white. The decoder rejects overlong runs and truncated input.

A monochrome request on RGB input computes
`(77R + 150G + 29B + 128) >> 8` before conversion. Progress measures
decoded rows on the current page. See [QPDL](qpdl.md) for the next stage.
