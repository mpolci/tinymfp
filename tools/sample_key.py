"""Generate a separate, revocable Mac credential for the seven print samples."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import secrets

ROOT=Path(__file__).resolve().parents[1]
KEY=ROOT/'backup/sample.key'


def token():
    value=KEY.read_bytes()
    if KEY.stat().st_mode & 0o077 or not re.fullmatch(b'[0-9a-f]{64}', value):
        raise SystemExit('Invalid sample key or insecure file permissions.')
    return value


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--init',action='store_true')
    parser.add_argument('--header',type=Path)
    args=parser.parse_args()
    if args.init and not KEY.exists():
        with KEY.open('xb') as f:
            os.fchmod(f.fileno(),0o600)
            f.write(secrets.token_hex(32).encode())
    if args.header:
        # Without a key, a build has no autonomous print capability.
        enabled=KEY.exists()
        digest=hashlib.sha256(token()).digest() if enabled else bytes(32)
        args.header.write_text('#define SAMPLE_ENABLED '+str(int(enabled))+'\n'
            'static const unsigned char sample_digest[32]={'+','.join(map(str,digest))+'};\n')
