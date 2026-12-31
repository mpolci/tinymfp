# Samsung status, supplies and job completion

## Decoding a sample

The first four bytes of request `0x02` form a big-endian status prefix.
The next four are toner percentages in **black, cyan, magenta, yellow**
order. For example, the following decodes an observed open-cover sample.

```sh
python3 tools/samsung_status.py --hex "04 08 03 01 24 59 59 59"
```

The [status table](../../tools/CLP-365-status.json) contains 88 rows
derived from the printer's StatusMonitorInfo report. The decoder applies
each row's mask, rejects conflicting severity bits and requires a unique
match. The third byte alone cannot distinguish standby from an open cover.
A zero or all-ones prefix is unavailable.

| Observed prefix | Verified state | IPP behavior when idle and enabled |
| --- | --- | --- |
| `01 01 01 FF` | Ready | Idle |
| `01 01 03 FF` | PowerSave | standby-report |
| `01 01 05 FF` | Warmingup | subunit-warming-up-report |
| `01 01 04 FF`, `09 01 04 FF` | Printing | Processing |
| `04 08 03 01` | FrontCoverOpen | door-open-error |
| `04 03 02 02` | FirstPaperEmpty | media-empty-error |

Both physical covers produced S2-4110. An empty or removed tray produced
M1-5012. Other labels are provisional. Only verified observations feed
model-specific IPP state. A class fault or active job takes priority.

The firmware samples at roughly 10 seconds when ready, 15 in standby,
two during printing or warm-up and three after recent output or for
alerts. IPP reads the cache. An open cover hides supplies even when
the reply still contains numbers. A value above 100 invalidates the set.

## Distinguishing delivery from completion

A successful USB transfer can precede physical printing by several
seconds. The [engine tracker](../../main/engine.c) reads 15 records of
five bytes each, newest first. Each record contains a four-byte big-endian
job ID and a one-byte state. The tracker requires the previous head to
shift by exactly one row for a direct job or two when a wake record
intervenes. An unrelated old completion cannot confirm the new job.

In one bench run the target reported state 8 at 2.15 seconds, state 1
at 7.15 seconds and state 2 at 12.40 seconds after USB transfer. The
printer still indicated Printing at the first state 2. Ready followed
at 14.78 seconds and a second state 2 at 14.90 seconds.

TinyMFP therefore requires observed printing, a first completion, a fresh
Ready observation and another completion for the same ID. Code 3 means
canceled. A gap, stale result or timeout can leave the outcome unconfirmed.
