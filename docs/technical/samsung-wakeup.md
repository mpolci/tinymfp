# Waking the CLP-365

The class port status and Samsung's detailed state are separate signals.
The CLP-365 reported `0x98` with the blue standby light, during
printing and with an open cover. `0x90` also lacks the normal no-error bit.
Neither value establishes sleep on its own.

## Decision procedure

1. Read a fresh class status. A ready value of `0x18` allows the document
   to proceed. Reject other values except the two candidates above.
2. After recent output, wait up to 90 seconds for ready. Do not send a
   second wake sequence while the previous job may still be printing.
3. Otherwise send one 47-byte QPDL sequence containing no pages. Wait up
   to 25 seconds for six continuous seconds of ready status. A transient
   ready indication can precede acceptance of a real document.
4. Stop on a fault, removal, cancellation or timeout. Never automatically
   resend the wake sequence or the document.

## Evidence and limits

Automatic wake-up from `0x98` was verified on the CLP-365. Evidence for
automatic wake-up from `0x90` is limited to simulation. The observed Samsung
standby prefix was `01 01 03 FF`. The separate deep-sleep signature
`AA AA AA` was not observed in those standby tests. TinyMFP does not
use the deep-sleep command for this case.

See [wake.c](../../main/wake.c), the [modeled scenarios](../../tests/wake.c)
and [job correlation](samsung-status.md#distinguishing-delivery-from-completion).
