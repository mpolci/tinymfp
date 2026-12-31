#!/usr/bin/env python3
"""Pinned HTTPS updates. Use --pair to authorize an update with the display PIN."""
import argparse, getpass, hashlib, http.client, json, os, re, secrets, socket, ssl
import subprocess, sys, time, tempfile
from contextlib import contextmanager
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
KEY = ROOT / 'backup/ota.key'
CERT = ROOT / 'backup/tls-cert.pem'
PINNED = ROOT / 'backup/https.pem'
IMAGE = ROOT / 'build/tinymfp.bin'

def token():
    value = KEY.read_bytes()
    if not re.fullmatch(b'[0-9a-f]{64}', value) or KEY.stat().st_mode & 0o077:
        raise SystemExit('Invalid OTA key or insecure file permissions.')
    return value

def provision():
    KEY.parent.mkdir(exist_ok=True,mode=0o700)
    with KEY.open('xb') as f:
        os.fchmod(f.fileno(),0o600)
        f.write(secrets.token_hex(32).encode())

def header(dest):
    digest = hashlib.sha256(token()).digest()
    Path(dest).write_text('static const unsigned char ota_digest[32] = {' +
                          ','.join(map(str,digest)) + '};\n')

def pin():
    if sys.platform == 'darwin':
        data = subprocess.check_output(['/usr/bin/swift',str(ROOT/'tools/pair.swift')]).strip()
    else:
        data = getpass.getpass('Web PIN shown on the P4: ').encode()
    if not re.fullmatch(b'[0-9]{8}',data):
        raise SystemExit('Pairing canceled.')
    return data

@contextmanager
def verified_connection(host, pem, tls_name):
    # Trust only the specific leaf, including a leaf issued by a local CA.
    # Check its exact DER bytes before sending a PIN or OTA credential.
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    ctx.verify_flags |= ssl.VERIFY_X509_PARTIAL_CHAIN
    ctx.load_verify_locations(cadata=pem)
    with socket.create_connection((host,443), timeout=6) as conn, \
         ctx.wrap_socket(conn, server_hostname=tls_name) as tls:
        if tls.getpeercert(binary_form=True) != ssl.PEM_cert_to_DER_cert(pem):
            raise SystemExit('P4 certificate mismatch. No data sent.')
        yield tls

def trust_certificate(host, source):
    pem = source.read_text(encoding='ascii').strip()
    if not re.fullmatch(r'-----BEGIN CERTIFICATE-----[a-zA-Z0-9+/=\r\n]+-----END CERTIFICATE-----', pem):
        raise SystemExit('Select a single public PEM certificate.')
    der = ssl.PEM_cert_to_DER_cert(pem)
    digest = hashlib.sha256(der).hexdigest().upper()
    print('Compare with HTTPS / SHA-256 in touchscreen Diagnostics:')
    print(digest[:32], digest[32:], sep='\n')
    if input('Does the entire fingerprint match? Type yes to continue: ').strip() != 'yes':
        raise SystemExit('Certificate unchanged.')
    with verified_connection(host, pem, 'tinymfp.local'):
        pass
    PINNED.parent.mkdir(exist_ok=True, mode=0o700)
    with tempfile.NamedTemporaryFile('w', dir=PINNED.parent, delete=False) as f:
        f.write(ssl.DER_cert_to_PEM_cert(der))
    os.replace(f.name, PINNED)
    print('Board certificate verified and saved.')

def request(host, method, path, headers, body=None):
    tls_name = 'tinymfp.local'
    if PINNED.exists():
        pem = PINNED.read_text()
    else:
        if not CERT.exists():
            raise SystemExit('Download the dashboard certificate and run --trust-cert FILE first.')
        name_file = CERT.with_name('tls-name.txt')
        if name_file.exists():
            tls_name = name_file.read_text().strip()
        if not tls_name:
            raise SystemExit('Missing certificate DNS name.')
        pem = CERT.read_text()
    with verified_connection(host, pem, tls_name) as tls:
        tls.settimeout(120 if body else 10)
        h = http.client.HTTPConnection('tinymfp.local')
        h.sock = tls
        h.request(method,path,body,headers={**headers,'Connection':'close','Content-Type':'application/octet-stream'})
        r = h.getresponse()
        limit = 262145 if path=='/samsung-xml' else 65536 if path in ('/', '/usb-trace') else 4096
        data = r.read(limit)
        if r.status != 200:
            raise SystemExit(f'{path} HTTP {r.status}: {data.decode(errors="replace")}')
        return data

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--host',default='tinymfp.local')
    group = parser.add_mutually_exclusive_group()
    group.add_argument('--init',action='store_true')
    group.add_argument('--header')
    group.add_argument('--trust-cert',type=Path,metavar='FILE',help='Verify and pin a downloaded public certificate')
    group.add_argument('--pair',action='store_true')
    group.add_argument('--status',action='store_true')
    args=parser.parse_args()
    if args.trust_cert: return trust_certificate(args.host,args.trust_cert)
    if args.init: return provision()
    if args.header: return header(args.header)
    auth={'X-TinyMFP-OTA':token()}
    def status(): return json.loads(request(args.host,'GET','/ota',auth))
    if args.status:
        print(status())
        return
    image=IMAGE.read_bytes()
    if not (4096 <= len(image) <= 0x380000 and image[0]==233 and image[12:14]==b'\x12\0'
            and image[32:36]==bytes.fromhex('3254cdab') and image[48:50]==b'2.'
            and image[80:112].rstrip(b'\0')==b'tinymfp'
            and image[-32:]==hashlib.sha256(image[:-32]).digest()
            and hashlib.sha256(token()).digest() in image):
        raise SystemExit('Invalid P4 image or OTA key mismatch.')
    expected = image[176:208].hex()
    if args.pair:
        auth={'X-TinyMFP':pin()}
        old=json.loads(request(args.host,'GET','/status',auth))
        auth_pair=auth
        auth={'X-TinyMFP-OTA':token()}
    else:
        old=status()
        auth_pair=auth
    print('Current:',old['firmware'],old['slot'],flush=True)
    if old.get('elf')==expected:
        print('Already installed.')
        return
    print(request(args.host,'POST','/ota',auth_pair,image).decode(),flush=True)
    time.sleep(5)
    for _ in range(25):
        try:
            new=status()
            if new['elf']==expected and new['slot']!=old['slot']:
                print('OTA update verified',new)
                return
        except (OSError,http.client.HTTPException):
            pass
        time.sleep(2)
    raise SystemExit('Could not confirm reboot. Check the display.')
if __name__=='__main__':
    main()
