"""Compile the actual USB writer against a DATA0/DATA1 model on the Mac."""
import subprocess
import tempfile
from pathlib import Path

root=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as td:
    stub=Path(td)
    for name in ['freertos/FreeRTOS.h','freertos/task.h','freertos/queue.h','usb/usb_host.h','esp_timer.h','esp_log.h']:
        f=stub/name
        f.parent.mkdir(exist_ok=True)
        f.touch()
    subprocess.run(['clang','-I',stub,'-I','main','-O2','-Wall','-Werror','-fsanitize=address,undefined',
                    'tests/usb_pipe.c','main/output.c','main/ampv.c','-lz','-o',stub/'writer'],cwd=root,check=True)
    subprocess.run([stub/'writer'],cwd=root,check=True)
