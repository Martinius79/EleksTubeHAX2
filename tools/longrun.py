# SPDX-License-Identifier: GPL-3.0-or-later
"""Long-run test of a clock (P5.8): record its state for days, then report resets and trends.

    python tools/longrun.py record <host> -o runs/ipstube [--every 60] [--serial PORT]
    python tools/longrun.py report runs/ipstube

`record` polls /api/status and /api/system every N seconds and appends one JSON line per sample
to samples.jsonl (also "unreachable" samples). An uptime that did not grow with the time since the
last sample is a reset: it is logged with the reset reason, and a stored core dump is downloaded
to coredump-<time>.bin (and erased on the clock with --clear-coredumps). With --serial the console
output is saved with host timestamps to serial.log (the port is opened without touching DTR/RTS,
so the clock is not reset). A password (D-023) is read from the environment variable
ELEKSTUBE_PASS, never from the command line. Stop with Ctrl+C; recording into an existing
directory continues it.

`report` summarises a recording: duration, availability, resets with reasons, core dumps, heap
trend (KB per day), lowest heap, WiFi disconnects and signal.

tools/longrun_addon records many clocks at once on a Home Assistant host, with this module.
"""

from __future__ import annotations

import argparse
import base64
import json
import os
import sys
import threading
import time
import urllib.error
import urllib.request
from dataclasses import dataclass, field
from pathlib import Path

RESET_REASONS = {0: "unknown", 1: "power-on", 2: "reset pin", 3: "restart", 4: "panic",
                 5: "interrupt watchdog", 6: "task watchdog", 7: "watchdog", 8: "deep sleep",
                 9: "brownout", 10: "SDIO"}

RESET_SLACK_S = 60  # clock drift, time corrections of the host, duration of the requests


def is_reset(last: dict | None, cur: dict) -> bool:
    """True if the clock started between two reachable samples, also if its uptime is higher."""
    if last is None:
        return False
    expected = last["uptime"] + cur["t"] - last["t"]
    return cur["uptime"] < last["uptime"] or cur["uptime"] < expected - RESET_SLACK_S


# --- recording -------------------------------------------------------------------------------


def _get(url: str, timeout: float = 10.0) -> bytes:
    req = urllib.request.Request(url)
    password = os.environ.get("ELEKSTUBE_PASS")
    if password:
        token = base64.b64encode(f"longrun:{password}".encode()).decode()
        req.add_header("Authorization", f"Basic {token}")
    with urllib.request.urlopen(req, timeout=timeout) as res:
        return res.read()


def _delete(url: str, timeout: float = 10.0) -> None:
    req = urllib.request.Request(url, method="DELETE")
    password = os.environ.get("ELEKSTUBE_PASS")
    if password:
        token = base64.b64encode(f"longrun:{password}".encode()).decode()
        req.add_header("Authorization", f"Basic {token}")
    urllib.request.urlopen(req, timeout=timeout).close()


def sample(base: str) -> dict:
    """One sample of the clock's state; {"ok": False, "error": ...} if it cannot be reached."""
    t = time.time()
    try:
        status = json.loads(_get(f"{base}/api/status"))
        system = json.loads(_get(f"{base}/api/system"))
    except (OSError, ValueError) as e:
        return {"t": round(t, 1), "ok": False, "error": str(e)[:120]}
    wifi = status.get("wifi", {})
    heap = system.get("heap", {})
    out = {
        "t": round(t, 1), "ok": True,
        "uptime": status.get("uptime"), "version": status.get("version"),
        "reset_reason": system.get("reset_reason"),
        "heap_free": heap.get("free"), "heap_min": heap.get("minimum"),
        "heap_largest": heap.get("largest"),
        "wifi": wifi.get("state"), "rssi": wifi.get("rssi"),
        "disconnects": wifi.get("disconnects"), "time_source": status.get("time", {}).get("source"),
        "face": status.get("face"), "safe_mode": "safe_mode" in status,
    }
    if "coredump" in system:
        out["coredump"] = system["coredump"]
    return out


def _serial_thread(port: str, path: Path, stop: threading.Event) -> None:
    import serial  # pyserial, only needed with --serial

    p = serial.Serial()
    p.port, p.baudrate, p.timeout = port, 115200, 0.2
    p.dtr = False  # opening must not reset the clock
    p.rts = False
    p.open()
    buf = b""
    with path.open("a", encoding="utf-8") as log:
        while not stop.is_set():
            buf += p.read(1024)
            *lines, buf = buf.split(b"\n")
            stamp = time.strftime("%Y-%m-%d %H:%M:%S")
            for line in lines:
                log.write(f"{stamp} {line.decode('utf-8', 'replace').rstrip()}\n")
            if lines:
                log.flush()
    p.close()


def record(host: str, out: Path, every: float, serial_port: str | None,
           clear_coredumps: bool) -> int:
    base = host if host.startswith("http") else f"http://{host}"
    out.mkdir(parents=True, exist_ok=True)
    stop = threading.Event()
    if serial_port:
        threading.Thread(target=_serial_thread, args=(serial_port, out / "serial.log", stop),
                         daemon=True).start()
    last: dict | None = None
    saved_dump: tuple | None = None
    print(f"recording {base} every {every:.0f} s into {out} (Ctrl+C to stop)")
    try:
        with (out / "samples.jsonl").open("a", encoding="utf-8") as f:
            while True:
                s = sample(base)
                if s["ok"]:
                    if is_reset(last, s):
                        reason = RESET_REASONS.get(s["reset_reason"], str(s["reset_reason"]))
                        print(f"{time.strftime('%H:%M:%S')} reset detected: {reason}")
                    last = s
                    dump = s.get("coredump")
                    key = (dump.get("size"), dump.get("pc"), dump.get("elf_sha256")) if dump else None
                    if dump and key != saved_dump:
                        name = f"coredump-{time.strftime('%Y%m%d-%H%M%S')}.bin"
                        try:
                            (out / name).write_bytes(_get(f"{base}/api/system/coredump", 30))
                            s["coredump_file"] = name
                            saved_dump = key
                            print(f"{time.strftime('%H:%M:%S')} core dump saved: {name} "
                                  f"({dump.get('reason', '')})")
                            if clear_coredumps:
                                _delete(f"{base}/api/system/coredump")
                        except (OSError, ValueError) as e:
                            print(f"core dump download failed: {e}")
                f.write(json.dumps(s, separators=(",", ":")) + "\n")
                f.flush()
                time.sleep(max(1.0, every))
    except KeyboardInterrupt:
        print("stopped")
    finally:
        stop.set()
    return 0


# --- report ----------------------------------------------------------------------------------


@dataclass
class Report:
    start: float = 0.0
    end: float = 0.0
    samples: int = 0
    unreachable: int = 0
    resets: list[tuple[float, str]] = field(default_factory=list)
    coredumps: list[str] = field(default_factory=list)
    heap_first: int | None = None
    heap_last: int | None = None
    heap_lowest: int | None = None   # lowest "minimum ever" reported by the firmware
    heap_slope_kb_day: float | None = None
    disconnects: int = 0
    rssi_min: int | None = None
    rssi_avg: float | None = None
    versions: list[str] = field(default_factory=list)
    safe_mode_samples: int = 0


def _slope(points: list[tuple[float, float]]) -> float | None:
    """Least-squares slope dy/dx, None for fewer than two distinct x values."""
    if len(points) < 2:
        return None
    n = len(points)
    mx = sum(p[0] for p in points) / n
    my = sum(p[1] for p in points) / n
    den = sum((p[0] - mx) ** 2 for p in points)
    if den == 0:
        return None
    return sum((p[0] - mx) * (p[1] - my) for p in points) / den


def analyse(samples: list[dict]) -> Report:
    """Summary of a list of samples (as written by `record`, in time order)."""
    r = Report()
    if not samples:
        return r
    r.start, r.end, r.samples = samples[0]["t"], samples[-1]["t"], len(samples)
    last = None
    last_disc = None
    rssi: list[int] = []
    heap_points: list[tuple[float, float]] = []
    segment: list[tuple[float, float]] = []
    slopes: list[tuple[float, float]] = []  # (slope, weight = duration) per run between resets

    def close_segment():
        if len(segment) >= 2:
            s = _slope(segment)
            if s is not None:
                slopes.append((s, segment[-1][0] - segment[0][0]))

    for s in samples:
        if not s.get("ok"):
            r.unreachable += 1
            continue
        if is_reset(last, s):
            r.resets.append((s["t"], RESET_REASONS.get(s.get("reset_reason"),
                                                       str(s.get("reset_reason")))))
            close_segment()
            segment = []
            last_disc = None
        last = s
        if s.get("coredump_file"):
            r.coredumps.append(s["coredump_file"])
        if s.get("version") and s["version"] not in r.versions:
            r.versions.append(s["version"])
        if s.get("safe_mode"):
            r.safe_mode_samples += 1
        free = s.get("heap_free")
        if free is not None:
            r.heap_first = free if r.heap_first is None else r.heap_first
            r.heap_last = free
            heap_points.append((s["t"], free))
            segment.append((s["t"], free))
        low = s.get("heap_min")
        if low is not None:
            r.heap_lowest = low if r.heap_lowest is None else min(r.heap_lowest, low)
        disc = s.get("disconnects")
        if disc is not None:
            if last_disc is not None and disc > last_disc:
                r.disconnects += disc - last_disc
            elif last_disc is None and disc:
                r.disconnects += disc  # counted since the (re)start
            last_disc = disc
        if s.get("wifi") == "connected" and s.get("rssi"):
            rssi.append(s["rssi"])
    close_segment()
    total = sum(w for _, w in slopes)
    if total > 0:  # time-weighted slope within runs, so a reset does not look like a leak
        r.heap_slope_kb_day = sum(s * w for s, w in slopes) / total * 86400 / 1024
    if rssi:
        r.rssi_min = min(rssi)
        r.rssi_avg = sum(rssi) / len(rssi)
    return r


def _fmt_time(t: float) -> str:
    return time.strftime("%Y-%m-%d %H:%M", time.localtime(t))


def format_report(r: Report) -> str:
    if not r.samples:
        return "no samples"
    hours = (r.end - r.start) / 3600
    up = 100.0 * (r.samples - r.unreachable) / r.samples
    lines = [
        f"Recording: {_fmt_time(r.start)} .. {_fmt_time(r.end)} ({hours:.1f} h, "
        f"{r.samples} samples)",
        f"Reachable: {up:.1f} % ({r.unreachable} samples unreachable)",
        f"Firmware: {', '.join(r.versions) or '?'}",
        f"Resets: {len(r.resets)}" + "".join(f"\n  {_fmt_time(t)}  {why}" for t, why in r.resets),
    ]
    if r.coredumps:
        lines.append("Core dumps: " + ", ".join(r.coredumps))
    if r.safe_mode_samples:
        lines.append(f"Safe mode: {r.safe_mode_samples} samples")
    if r.heap_first is not None:
        trend = (f"{r.heap_slope_kb_day:+.1f} KB/day" if r.heap_slope_kb_day is not None
                 else "n/a")
        lines.append(f"Heap free: {r.heap_first // 1024} -> {r.heap_last // 1024} KB, trend "
                     f"{trend}, lowest ever {(r.heap_lowest or 0) // 1024} KB")
    lines.append(f"WiFi disconnects: {r.disconnects}")
    if r.rssi_avg is not None:
        lines.append(f"Signal: average {r.rssi_avg:.0f} dBm, weakest {r.rssi_min} dBm")
    return "\n".join(lines)


def load(path: Path) -> list[dict]:
    file = path / "samples.jsonl" if path.is_dir() else path
    out = []
    with file.open(encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line:
                try:
                    out.append(json.loads(line))
                except ValueError:
                    pass  # a line cut by a crash of the recorder
    return out


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("record", help="poll a clock and record samples")
    r.add_argument("host", help="host name or address, e.g. elekstube-a1b2c3.local")
    r.add_argument("-o", "--out", type=Path, required=True, help="output directory")
    r.add_argument("--every", type=float, default=60, help="seconds between samples")
    r.add_argument("--serial", help="also log the serial console of this port")
    r.add_argument("--clear-coredumps", action="store_true",
                   help="erase a core dump on the clock after downloading it")
    p = sub.add_parser("report", help="summarise a recording")
    p.add_argument("path", type=Path, help="recording directory or samples.jsonl")
    a = ap.parse_args(argv)
    if a.cmd == "record":
        return record(a.host, a.out, a.every, a.serial, a.clear_coredumps)
    print(format_report(analyse(load(a.path))))
    return 0


if __name__ == "__main__":
    sys.exit(main())
