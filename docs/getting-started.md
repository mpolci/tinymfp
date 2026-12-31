# Build TinyMFP from source

This guide builds the ESP32-P4 application without connecting a board.
The target is the Guition JC4880P443C_I_W with 16 MB flash and 32 MB PSRAM.
The ESP32-C6 provides Wi-Fi and runs separate firmware.

## Prepare the environment

Use ESP-IDF 6.1 with the ESP32-P4 toolchain, Bash and Python 3.10 or later. Activate the ESP-IDF environment in your
shell before running the commands below. The first build needs access to
the ESP component registry unless the dependencies are already cached.

```sh
git clone https://github.com/mpolci/tinymfp.git
cd tinymfp
idf.py --version
```

## Set up one board

Run this command once in a new checkout for a new board.

```sh
python3 tools/ota.py --init
```

This creates `backup/ota.key`. The build embeds its digest in the application.
Since 2.7.1, a fresh board creates its own [HTTPS identity](https.md)
on first boot. Leave the legacy TLS partition blank on a new installation.
The old `identity.sh` script is only for legacy provisioning.

Keep a private backup of this directory for future builds. If you move an
existing installation to another computer, restore its directory instead
of generating new credentials. Use separate credentials for each board.

## Compile

```sh
bash build.sh
```

The script generates headers, checks the Samsung status table and runs
ESP-IDF in a temporary directory. Run it again after changing the source.
Use the checked-in defaults and dependency lock file.

| Local output | Purpose |
| --- | --- |
| `build/tinymfp.bin` | Application image for one OTA slot |
| `build/tinymfp.elf` | Debug symbols and executable |
| `build/partition_table/partition-table.bin` | Board-specific flash layout |

## Before installing

**Do not run the generic flash command printed by ESP-IDF.** The application
image alone is insufficient for a first installation. The prototype kept
the factory bootloader and demo storage, and used a separate TLS partition.
Its cache settings match that bootloader. Other factory images may differ.

The [partition table](../partitions.csv) describes the prototype layout.
Before writing flash, back up the entire device and verify its existing
layout. On the prototype, the 48 KiB starting at `0xd20000` were unused
before installation. TinyMFP uses this range for OTA metadata, settings
and TLS credentials. A previously configured board may already have data
there. First installation on a second board has not been verified.

OTA updates replace only the P4 application. They leave the partition
table, TLS identity and C6 firmware unchanged. The earlier prototype
firmware rejects TinyMFP images because the embedded project name changed.

## Existing boards with a different certificate name

An OTA update preserves the certificate in the TLS partition. If the
board was renamed, keep its original public certificate in
`backup/tls-cert.pem` and put the original certificate DNS name on one
line in `backup/tls-name.txt`. The OTA client still checks the certificate
name and exact certificate. The optional file affects only the command-line
client. It does not change browser trust or the board's advertised name.

After changing the certificate, [pair the OTA tool](https.md#command-line-ota).
Use `python3 tools/ota.py --status` to check the running version without
updating the board. The command needs the OTA key for the running build.
