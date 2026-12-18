"""Run the graphical fixture on its own desktop without switching the user desktop."""
from pathlib import Path
import subprocess
import sys
import uuid

import win32event
import win32process
import win32service


def run(folder, output):
    desktop_name = "DMTest_" + uuid.uuid4().hex
    desktop = win32service.CreateDesktop(desktop_name, 0, 0x000F01FF, None)
    info = win32process.STARTUPINFO()
    info.lpDesktop = desktop_name
    exe = folder / "DllHost.exe"
    args = [str(exe), str(folder / "NightreignDamageMeter.dll"), str(output), "--overlay"]
    process, thread, pid, tid = win32process.CreateProcess(
        str(exe), subprocess.list2cmdline(args), None, None, False, 0, None, str(folder), info)
    print(f"Offline host pid={pid}", flush=True)
    try:
        if win32event.WaitForSingleObject(process, 75000) != win32event.WAIT_OBJECT_0:
            win32process.TerminateProcess(process, 1)
            raise TimeoutError("Offline readback exceeded 75 s")
        code = win32process.GetExitCodeProcess(process)
        if code:
            raise RuntimeError(f"Offline host exit 0x{code:08x}")
    finally:
        thread.Close()
        process.Close()
        desktop.CloseDesktop()


if __name__ == "__main__":
    run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
