# Changelog

## 2.7.0 (unreleased)

First planned public firmware release, continuing from prototype 2.6.31.

- Print from macOS via AirPrint to a Samsung CLP-365 over USB.
- Switch the dashboard and touchscreen between English and Italian.
- Monitor printer status and estimated toner levels on the touchscreen and web interface.
- Use `tinymfp.local` for network discovery and a locally built `tinymfp.bin` for firmware updates.

The prototype's OTA updater checks the embedded project name and rejects
direct TinyMFP updates. The development board migrated through a one-off
intermediate build that copied Wi-Fi settings and startup preferences.
That build is specific to the prototype and is not part of this release.
Scanner support is still planned.
