#!/bin/bash
# One local TLS identity for this board. It never enters the app binary.
set -eu
cd "$(dirname "$0")"
umask 077
mkdir -p backup
cd backup
if [[ ! -f tls.bin && -f tls-cert.pem && -f tls-name.txt && ! -e tls-key.pem ]]; then
    echo "Using the existing board certificate for OTA. No TLS partition image generated."
    exec openssl x509 -in tls-cert.pem -noout -fingerprint -sha256
fi
if [[ ! -f tls.bin && ( -e tls-cert.pem || -e tls-key.pem || -e tls-name.txt ) ]]; then
    echo "Existing TLS files found. Restore the original TLS partition image before provisioning." >&2
    exit 1
fi
if [[ ! -f tls.bin ]]; then
    openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes \
      -subj '/CN=TinyMFP' -addext 'subjectAltName=IP:192.168.4.1,DNS:tinymfp.local' \
      -days 730 -keyout tls-key.pem -out tls-cert.pem
    python3 - <<'PY'
from pathlib import Path
def block(file):
    b = Path(file).read_bytes()
    assert len(b) < 4096
    return b.ljust(4096, b'\0')
Path('tls.bin').write_bytes(block('tls-cert.pem') + block('tls-key.pem'))
PY
fi
openssl x509 -in tls-cert.pem -noout -fingerprint -sha256
