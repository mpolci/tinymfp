# CLP-365 QPDL output

The [encoder](../../main/qpdl.c) implements the model 3 path for A4,
single-sided printing on plain paper. The PJL wrapper selects QPDL,
600 dpi and two bits per pixel. The final job prefix depends on the
rendered content and is inserted after page conversion.

## Band order and compression

Each plane has 54 stripes. The first 53 carry 128 rows each and the last
carries 32. Each bitmap row occupies 1,216 bytes, including zero padding.
The renderer can emit cyan as it arrives. It defers magenta, yellow and
black so the printer receives planes in order. A deferred stripe stays
raw if compression would take more memory than the source bitmap.

[band.c](../../main/band.c) uses the JBIG-KIT arithmetic coder directly
with a fixed two-line template. The band record carries the plane number,
stripe index, payload length and a four-byte sum of encoded payload bytes.
This sum is distinct from the job CRC used for comparison.

## Storage and validation

The [spool](../../main/output.c) keeps the first 12 MiB in RAM. The
[overflow file](../../main/spill.c) reserves space for data displaced by
the final PJL prefix. The writer validates overflow data before USB
delivery. Failures reject the job. The file is deleted on normal cleanup.

[Band tests](../../tests/bands.c) compare 48 stripes against the reference
encoder. [Storage tests](../../tests/spill.c) exercise corruption,
short writes, cancellation, byte order and the 64 MiB total limit.
