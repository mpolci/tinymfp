# Changelog

## 2.7.2 (unreleased)

- Regenerate or upload a certificate with a single confirmation.
- Check HTTPS locally after restart and restore the previous identity
  automatically if the new one fails the check.

## 2.7.1 (development build)

- Generate an HTTPS identity on first boot and preserve existing board certificates.
- Inspect, download, renew or import certificates from the bilingual dashboard.
- Try a replacement for five minutes and confirm it after verifying the
  fingerprint on the touchscreen. Unconfirmed trials revert on restart.
- Pair the command-line OTA client with the downloaded public certificate.

## 2.7.0 (development build)

First TinyMFP build, continuing from prototype 2.6.31.

- Print from macOS via AirPrint to a Samsung CLP-365 over USB.
- Switch the dashboard and touchscreen between English and Italian.
- Monitor printer status and estimated toner levels on the touchscreen and web interface.
- Use `tinymfp.local` for network discovery and a locally built `tinymfp.bin` for firmware updates.

The prototype's OTA updater checks the embedded project name and rejects
direct TinyMFP updates. The development board migrated through a one-off
intermediate build that copied Wi-Fi settings and startup preferences.
That build is specific to the prototype and is not part of this release.
Scanner support is still planned.
