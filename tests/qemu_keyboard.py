"""Exercise keyboard make/break on IRQ1 alone and with the PIT running."""

import subprocess
import sys
import tempfile
import time
from pathlib import Path


def send_when_ready(qemu, debug_log, marker, key):
    deadline = time.monotonic() + 30
    while time.monotonic() < deadline:
        if qemu.poll() is not None:
            raise RuntimeError(f"QEMU exited before keyboard phase {marker!r}")
        if debug_log.exists() and marker in debug_log.read_bytes():
            qemu.stdin.write(f"sendkey {key} 80\n")
            qemu.stdin.flush()
            return
        time.sleep(0.02)
    raise TimeoutError(f"Kernel did not reach keyboard phase {marker!r}")


def run(iso):
    with tempfile.TemporaryDirectory() as directory:
        debug_log = Path(directory) / "keyboard-phases"
        command = [
            "qemu-system-x86_64", "-cdrom", iso, "-display", "none", "-serial", "none",
            "-no-reboot", "-monitor", "stdio", "-debugcon", f"file:{debug_log}",
            "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
        ]
        with subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL,
                              text=True) as qemu:
            try:
                send_when_ready(qemu, debug_log, b"K", "a")
                send_when_ready(qemu, debug_log, b"T", "b")
                status = qemu.wait(timeout=30)
                if status != 33:
                    raise RuntimeError(f"Keyboard test exited with {status}, expected 33")
            finally:
                if qemu.poll() is None:
                    qemu.kill()
    print("PASS: keyboard IRQ1, register preservation, key releases and PIT sleep")


if __name__ == "__main__":
    run(sys.argv[1])
