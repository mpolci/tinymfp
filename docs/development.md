# Development and testing

Use [the build guide](getting-started.md) for ESP-IDF and board credentials.
The host tests below run independently of those credentials. The tested
host is macOS with Clang, Python 3, Node.js, zlib, CommonCrypto and CUPS.

## Run without a board

From the repository root, run the following commands.

```sh
bash tests/run.sh
python3 tests/check.py
```

The first command runs the dashboard in a Node.js mock and compiles native
tests with address and undefined behavior sanitizers. It checks queue
recovery, gestures, startup settings, engine tracking, toner samples, USB
transport, wake-up, JBIG output, color separation and temporary storage.
The spill test uses temporary files. Neither command needs a printer.

The second command starts a loopback-only IPP server and uses CUPS
`ipptool` with generated A4 fixtures. It checks a two-page 300 dpi RGB
job, a 600 dpi grayscale job, malformed input and a separate Create-Job
and Send-Document exchange. It requires permission to bind a local socket.

## Simulate on a board

Pause the queue and wait for idle. To send the generated documents to
the board's simulation endpoint, run the following command.

```sh
python3 tests/check.py tinymfp.local
```

The simulation changes the displayed job and uses conversion resources.
It does not send documents to the printer. Inspect physical output
separately before claiming support for a new printer, board or firmware.

## Check supply reporting

To check the physical printer's supply attributes without printing,
wait for a fresh toner reading with both covers closed. Then run

```sh
ipptool -t -T 20 ipp://tinymfp.local:631/ipp/print tests/check_ipp_supplies.test
```

## Update status labels

The status names and masks live in [the JSON table](../tools/CLP-365-status.json).
Edit both languages in [samsung_labels.py](../tools/samsung_labels.py).
Only add a name to VERIFIED after reproducing the physical condition.
Regenerate the C table and run the host suite.

```sh
python3 tools/samsung_status.py --header main/samsung_rows.inc
bash tests/run.sh
```

## Board checks before a release

- Verify a clean build and record the board revision and SDK version.
- Check first setup, login, language switching in both directions and
  persistence after power loss. Check the touchscreen for clipped text.
- Confirm that software restarts leave the queue paused. Check one-job
  expiry and automatic startup with an empty client queue.
- Run the simulation above. Then check actual grayscale, color and mixed
  A4 pages, including a job from standby. Verify the sheets in the tray.
- Test an oversized job with and without microSD. Check for temporary files.
- Test cover and tray warnings, reconnection, cancellation and an OTA
  update from an existing TinyMFP installation.

Publish source only. Keep credentials, generated binaries, snapshots of
device storage and private print samples out of Git.

## Certificate tests

With ESP-IDF 6.1 active on macOS, use CMake, Clang and OpenSSL 3 to
run the host tests. No board credentials are needed.

```sh
bash tests/certificate.sh
python3 tests/certificate_client.py
```

The C tests build the SDK's Mbed TLS sources for the host and use a
memory-backed flash model. They exercise first boot, legacy loading,
key matching, SANs, storage failures, rollback and automatic activation. The loopback test checks HTTPS success, a mismatched leaf and an HTTP error.
The Python tests use local socket pairs and temporary certificates. The
dashboard tests in `tests/run.sh` exercise both languages.

Before deployment on another board, verify first boot with blank TLS
storage, compare the touchscreen fingerprint, test generation and
import, and check that the board automatically selects the new identity. Check the OTA client
after updating its pin. Keep a recoverable flash backup for these tests.
