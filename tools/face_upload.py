# SPDX-License-Identifier: GPL-3.0-or-later
"""Upload .etf clock faces to a running clock over the serial console (no flashing needed).

    python tools/face_upload.py PORT out/faces/neon-outline_135x240.etf [...] [--set]

The face name is the file name without _<W>x<H>.etf. DTR/RTS stay inactive, so opening the port
does not reset the clock. Close other programs that use the port first.
"""

from __future__ import annotations

import argparse
import re
import sys
import time
from pathlib import Path

import serial

LINE_BYTES = 256  # PUT_LINE_BYTES in components/cli/cli.c


def face_name(path: Path) -> str:
    m = re.fullmatch(r"([a-z0-9_-]+)_\d+x\d+\.etf", path.name)
    if not m:
        raise ValueError(f"{path.name}: expected <name>_<W>x<H>.etf")
    return m.group(1)


def wait_for(port: serial.Serial, pattern: str, timeout: float) -> str:
    """Read lines until one matches; log lines of the firmware are skipped."""
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        line = port.readline().decode("utf-8", "replace").strip()
        if re.search(r"^(error|usage):|^unknown|^Unrecognized", line):
            raise RuntimeError(line)
        m = re.search(pattern, line)
        if m:
            return m.group(0)
    raise TimeoutError(f"no answer ({pattern})")


def upload(port: serial.Serial, path: Path) -> None:
    data = path.read_bytes()
    port.write(b"\r\n")
    time.sleep(0.2)
    port.reset_input_buffer()
    port.write(f"face put {face_name(path)} {len(data)}\r\n".encode())
    wait_for(port, r"PUT 0$", 5)
    for pos in range(0, len(data), LINE_BYTES):
        chunk = data[pos:pos + LINE_BYTES]
        port.write(chunk.hex().encode() + b"\n")
        wait_for(port, rf"PUT {pos + len(chunk)}$", 10)
    wait_for(port, r"^stored$", 20)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("port")
    ap.add_argument("files", nargs="+", type=Path)
    ap.add_argument("--set", action="store_true", help="select the last uploaded face")
    a = ap.parse_args(argv)
    port = serial.Serial()
    port.port, port.baudrate, port.timeout = a.port, 115200, 0.2
    port.dtr = port.rts = False
    try:
        port.open()
    except serial.SerialException as e:
        print(f"error: {e}", file=sys.stderr)
        print("Is the port right and not in use by another program (console)?", file=sys.stderr)
        return 1
    try:
        for path in a.files:
            t0 = time.monotonic()
            upload(port, path)
            print(f"{path.name}: {path.stat().st_size} bytes in {time.monotonic() - t0:.1f} s")
        if a.set:
            port.write(f"face set {face_name(a.files[-1])}\r\n".encode())
            time.sleep(0.5)
    except (RuntimeError, TimeoutError, ValueError) as e:
        port.write(b"\r\nabort\r\n")  # ends a started upload
        print(f"error: {e}", file=sys.stderr)
        return 1
    finally:
        port.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
