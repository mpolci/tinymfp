"""Run the board's TLS probe against a loopback-only HTTPS server."""
import socket
import ssl
import subprocess
import tempfile
from pathlib import Path

with tempfile.TemporaryDirectory() as tmp:
    def identity(name):
        key = Path(tmp, name+'.key')
        cert = Path(tmp, name+'.pem')
        subprocess.run(['openssl','req','-new','-x509','-newkey','ec','-nodes',
                        '-pkeyopt','ec_paramgen_curve:prime256v1','-subj','/CN=tinymfp.local',
                        '-addext','subjectAltName=DNS:tinymfp.local','-keyout',key,'-out',cert],
                       capture_output=True,check=True)
        return cert,key

    cert,key = identity('server')
    wrong,_ = identity('other')
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(cert,key)
    with socket.socket() as sock:
        sock.bind(('127.0.0.1',0))
        sock.listen()
        sock.settimeout(4)
        for pin,status,expected in [(cert,200,1),(wrong,200,0),(cert,500,0)]:
            with subprocess.Popen(['build/host-mbed/probe',pin,str(sock.getsockname()[1]),str(expected)]) as p:
                conn,_ = sock.accept()
                conn.settimeout(4)
                try:
                    with ctx.wrap_socket(conn,server_side=True) as tls:
                        assert tls.recv(1024).startswith(b'GET /health HTTP/1.1')
                        tls.sendall(f'HTTP/1.1 {status} Test\r\nContent-Length: 0\r\n\r\n'.encode())
                except ssl.SSLError:
                    assert pin==wrong
                assert p.wait(timeout=5)==0,(pin,status,expected)
    print('HTTPS probe: success, certificate mismatch and HTTP failure OK')
