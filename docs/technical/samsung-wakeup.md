# Waking the CLP-365

The class port status and Samsung's detailed state are separate signals.
On the prototype, `0x98` occurred with the blue standby light, during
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

The prototype printed successfully after nine wake-ups from `0x98`.
The automatic path from `0x90` was simulated. The observed Samsung
standby prefix was `01 01 03 FF`. The separate deep-sleep signature
`AA AA AA` was not observed in those standby tests. TinyMFP does not
use the deep-sleep command for this case.

See [wake.c](../../main/wake.c), the [26 modeled scenarios](../../tests/wake.c)
and [job correlation](samsung-status.md#distinguishing-delivery-from-completion).
