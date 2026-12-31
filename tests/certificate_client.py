"""Test OTA trust decisions against a temporary TLS peer over a local socket pair."""
import socket
import ssl
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import ota


class Pairing(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        pin = patch.object(ota, 'PINNED', self.root / 'pin.pem')
        pin.start()
        self.addCleanup(pin.stop)
        self.cert, self.server = self.identity('tinymfp.local')

    def identity(self, host):
        cert = self.root / (host + '.pem')
        key = self.root / (host + '.key')
        subprocess.run(['openssl', 'req', '-new', '-x509', '-newkey', 'ec',
                        '-pkeyopt', 'ec_paramgen_curve:prime256v1', '-nodes',
                        '-subj', '/CN=' + host, '-addext', 'subjectAltName=DNS:' + host,
                        '-keyout', key, '-out', cert], check=True, capture_output=True)
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(cert, key)
        return cert, ctx

    def connect(self, source, answer='yes'):
        client, server = socket.socketpair()
        client.settimeout(4)
        server.settimeout(4)

        def reply():
            try:
                with self.server.wrap_socket(server, server_side=True) as tls:
                    self.assertFalse(tls.recv(1))
            except (ssl.SSLError, BrokenPipeError, ConnectionResetError):
                pass  # An untrusted server receives a TLS alert.

        pool = ThreadPoolExecutor(max_workers=1)
        worker = pool.submit(reply)
        try:
            with patch.object(socket, 'create_connection', return_value=client), \
                 patch('builtins.input', return_value=answer), patch('builtins.print'):
                ota.trust_certificate('tinymfp.local', source)
        finally:
            client.close()
            pool.shutdown()
            worker.result()

    def test_pair_and_decline(self):
        self.connect(self.cert)
        self.assertEqual(self.cert.read_bytes(), ota.PINNED.read_bytes())
        with self.assertRaises(SystemExit):
            self.connect(self.cert, 'no')
        self.assertEqual(self.cert.read_bytes(), ota.PINNED.read_bytes())

    def test_wrong_name_and_different_peer(self):
        other, server = self.identity('other.local')
        with self.assertRaises(ssl.SSLError):
            self.connect(other)
        self.server = server
        with self.assertRaises(ssl.SSLError):
            self.connect(other)
        self.assertFalse(ota.PINNED.exists())

    def test_mixed_pem(self):
        self.cert.write_text(self.cert.read_text() + '-----BEGIN PRIVATE KEY-----')
        with self.assertRaises(SystemExit):
            ota.trust_certificate('tinymfp.local', self.cert)
        self.assertFalse(ota.PINNED.exists())


if __name__ == '__main__':
    unittest.main()
