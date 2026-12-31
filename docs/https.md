# HTTPS certificates

The board uses one HTTPS identity for both the web dashboard and
command-line OTA. Printing still uses IPP on the local network.

## First boot and existing boards

On a new installation with no TLS identity, TinyMFP generates a P-256
private key and a self-signed certificate on the controller. No computer
or internet connection is needed at boot. The certificate covers
`tinymfp.local` and the setup address `192.168.4.1`. A DHCP address on
your home network is not covered.

The controller may have no wall clock at startup. The first certificate
starts one day before the firmware build timestamp and expires 729 days
after that timestamp. Build from fresh sources with an accurate clock.
When renewing through the browser, check the browser device's date first.
The board uses that time for generation and upload date checks.

An upgrade preserves a working legacy TLS partition, even if the board
was renamed. Use the dashboard to replace that certificate. An old name
or a self-signed certificate may cause a browser warning. Verify the
fingerprint independently before entering the PIN. Never accept an
unexpected certificate solely because the page looks familiar.

## Verify the board

1. Hold the diagnostics area on the touchscreen for one second. In setup
   mode hold the footer. Find **HTTPS / SHA-256** at the bottom.
2. Open the certificate viewer for the HTTPS connection in your browser.
   Compare all 64 hexadecimal digits of the leaf certificate's SHA-256
   fingerprint with the four lines on the display. Ignore separators.
3. If they differ, stop. Otherwise sign in with the current Web PIN.
4. Open **HTTPS certificate**. Check the hostname, issuer and expiry.
   The dashboard reports name and date checks. Browser trust is separate.

## Renew or import

Pause printing and wait for an idle queue. Keep access to the display
throughout the change. Choose one option under **HTTPS certificate**.

- **Generate on board** creates a fresh key pair and certificate. The
  private key stays on the board.
- **Use your own certificate** accepts a single PEM leaf certificate
  (up to 3,071 bytes) and its matching unencrypted P-256 private key
  (up to 767 bytes). The certificate must include the DNS subject
  alternative name `tinymfp.local` and permit TLS server use. Include
  the setup IP if you also need a matching name during setup. Upload
  over a verified HTTPS connection only. Do not upload a CA private key.
  The firmware checks the key pair, usage, name and dates. It does not
  validate a CA chain or check revocation.

Review the new fingerprint and save it before selecting **Try certificate
and restart**. The current connection still uses the old certificate until
the board restarts. Stop if your browser reports an unexpected fingerprint.

### Five-minute trial

Reload the page, verify the new fingerprint against the touchscreen and
enter the new PIN. In setup mode you may need to rejoin the setup network.
Select **Keep certificate** to commit the change. Choose **Restore and
restart** to cancel it. The timer starts during boot. Printing and firmware
updates are paused during the trial.

If you cannot reconnect, wait for the automatic restart or power-cycle
the board. The trial is valid for one boot. Without confirmation the next
boot uses the previous identity. After a successful change download the
active certificate and update any pinned clients.

## Command-line OTA

**Download public certificate** exports only the current public PEM leaf.
For a first pairing or after confirming a replacement, run the following
commands from the project directory with Python 3.10 or later and OpenSSL
support for partial chains.

```sh
python3 tools/ota.py --trust-cert ~/Downloads/tinymfp.pem
python3 tools/ota.py --status
```

Compare the fingerprint printed by the tool with the display before
typing `yes`. The client checks the live peer's name and exact certificate
before replacing `backup/https.pem`. Pairing sends no PIN or OTA key. It
does not change system trust settings or replace the separate OTA key.
Keep your original board credentials for recovery.

## Storage

TinyMFP writes the candidate to a different NVS record from the confirmed
pair and verifies the stored bytes. The legacy TLS partition is read-only.
Old credentials may remain in flash. The default build does not provide
encrypted storage for these records. Protect the device, flash dumps and
any private keys used for imports. Resetting NVS can remove the active
identity and Wi-Fi settings.
