"""Run locally with Python 3 on macOS, or pass an IP to test the physical P4."""
import http.client, struct, subprocess, sys, tempfile
from pathlib import Path
import os

os.chdir(Path(__file__).resolve().parents[1])
def run(*args, **kw):
    subprocess.run(args, check=True, timeout=50, **kw)

def ipp(op, attrs=b'', data=b'', code=0):
    def attr(tag,key,val):
        return struct.pack('>BH',tag,len(key))+key+struct.pack('>H',len(val))+val
    blob=(struct.pack('>HHIB',0x200,op,123,1)+attr(71,b'attributes-charset',b'utf-8')
          +attr(72,b'attributes-natural-language',b'en')+attr(69,b'printer-uri',uri.encode())
          +attrs+b'\3'+data)
    c=http.client.HTTPConnection(host,port,timeout=30)
    c.request('POST','/ipp/simulate',blob,{'Content-Type':'application/ipp'})
    r=c.getresponse()
    result=r.read()
    c.close()
    assert r.status==200 and result[:8]==struct.pack('>HHI',0x200,code,123),result[:32]
    return result

def checks():
    run('ipptool','-t','-T','20',uri,'get-printer-attributes.test')
    for kind,dpi,pages,framing in [('srgb_8',300,2,'-C'),('sgray_8',600,1,'-L')]:
        with open(tmp/'sample.urf','wb') as f:
            run(tmp/'fixture',kind,str(dpi),str(pages),stdout=f)
        image=(tmp/'sample.urf').read_bytes()
        run('ipptool','-t','-T','25',framing,'-d','filetype=image/urf','-f',tmp/'sample.urf',uri,'print-job.test')
        if proc:
            import select
            assert select.select([proc.stdout],[],[],2)[0]
            line=list(map(int,proc.stdout.readline().split()))
            assert line==[pages,*struct.unpack('>II',image[24:32]),dpi,image[12],len(image)],line
            print('Received:',line)
    ipp(4)
    if proc:
        ipp(2,data=image[:-5],code=0x411)
        ipp(2,data=b'not an image',code=0x411)
    create=ipp(5)
    offset=create.index(b'job-id\0\4')+8
    job=b'!\0\6job-id\0\4'+create[offset:offset+4]
    ipp(6,job,image)
    assert b'job-completed-successfully' in ipp(9,job)
    print('Create-Job / Send-Document / Get-Job-Attributes OK')

with tempfile.TemporaryDirectory() as td:
    tmp=Path(td)
    run('clang','-Wall','-Wextra','tests/fixture.c','-lcups','-o',tmp/'fixture')
    proc=None
    if len(sys.argv)>1:
        host,port=sys.argv[1],631
    else:
        run('clang','-Wall','-Wextra','-Werror','-I','main','-O2','main/ipp.c','main/output.c','main/qpdl.c','main/band.c','-lz','tests/local.c','-o',tmp/'server')
        proc=subprocess.Popen([tmp/'server'],stdout=subprocess.PIPE,text=True)
        host,port='127.0.0.1',int(proc.stdout.readline())
    uri=f'ipp://{host}:{port}/ipp/simulate'
    try: checks()
    finally:
        if proc:
            proc.terminate()
            proc.wait()
