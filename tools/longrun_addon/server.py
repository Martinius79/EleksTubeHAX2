# SPDX-License-Identifier: GPL-3.0-or-later
"""Long-run recorder for many clocks, a Home Assistant add-on (P5.8), see DOCS.md.

A thread samples every clock with longrun.py; the HTTP server shows the result (ingress).
"""

from __future__ import annotations

import json
import os
import re
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

import longrun

HERE = Path(__file__).resolve().parent
PORT = 8099
INGRESS = "172.30.32.2"  # the only address Home Assistant forwards requests from
CRASHES = {longrun.RESET_REASONS[i] for i in (4, 5, 6, 7, 9)}
TREND_AFTER_H = 48  # a shorter run shows the daily rhythm, not a trend
LOW_HEAP = 8 * 1024  # below this at any time, the next larger request may fail
MAX_POINTS = 400
FILE_NAME = re.compile(r"(log|coredump)-[0-9-]+\.(txt|bin)")


def folder_name(host: str) -> str:
    """Directory of a clock: its host name without scheme, port and domain (addresses stay)."""
    host = re.sub(r"^https?://", "", host.strip()).split("/")[0].split(":")[0]
    if not re.fullmatch(r"[0-9.]+", host):
        host = host.split(".")[0]
    return re.sub(r"[^A-Za-z0-9._-]", "_", host).strip(".") or "clock"


def dump_key(sample: dict) -> str | None:
    dump = sample.get("coredump")
    return json.dumps(dump, sort_keys=True) if dump else None


class Clock:
    """One clock: samples it and stores what it finds in its own directory."""

    def __init__(self, host: str, data: Path):
        self.host = host.strip()
        self.base = self.host if self.host.startswith("http") else f"http://{self.host}"
        self.dir = data / folder_name(host)
        self.dir.mkdir(parents=True, exist_ok=True)
        self.file = self.dir / "samples.jsonl"
        self.lock = threading.Lock()
        self.last: dict | None = None
        self.saved_dump: str | None = None
        for s in self.samples(0):  # go on after a restart of the add-on
            if s.get("ok"):
                self.last = s
                if s.get("coredump_file"):
                    self.saved_dump = dump_key(s)

    def samples(self, since: float) -> list[dict]:
        if not self.file.exists():
            return []
        with self.lock:
            return [s for s in longrun.load(self.file) if s.get("t", 0) >= since]

    def _save(self, path: str, name: str) -> str | None:
        try:
            (self.dir / name).write_bytes(longrun._get(f"{self.base}{path}", 30))
            return name
        except OSError as e:
            print(f"{self.dir.name}: {path} failed: {e}")
            return None

    def poll(self) -> None:
        s = longrun.sample(self.base)
        stamp = time.strftime("%Y%m%d-%H%M%S")
        if s["ok"]:
            if longrun.is_reset(self.last, s):
                reason = longrun.RESET_REASONS.get(s["reset_reason"], str(s["reset_reason"]))
                print(f"{self.dir.name}: reset ({reason})")
                name = self._save("/api/log", f"log-{stamp}.txt")
                if name:
                    s["log_file"] = name
            if s.get("coredump") and dump_key(s) != self.saved_dump:
                name = self._save("/api/system/coredump", f"coredump-{stamp}.bin")
                if name:
                    s["coredump_file"] = name
                    self.saved_dump = dump_key(s)
            self.last = s
        with self.lock, self.file.open("a", encoding="utf-8") as f:
            f.write(json.dumps(s, separators=(",", ":")) + "\n")

    def prune(self, before: float) -> None:
        """Drop samples older than `before`."""
        with self.lock:
            if not self.file.exists():
                return
            samples = longrun.load(self.file)
            keep = [s for s in samples if s.get("t", 0) >= before]
            if len(keep) == len(samples):
                return
            tmp = self.file.with_suffix(".tmp")
            tmp.write_text("".join(json.dumps(s, separators=(",", ":")) + "\n" for s in keep),
                           encoding="utf-8")
            tmp.replace(self.file)


def thin(points: list[list], limit: int = MAX_POINTS) -> list[list]:
    """At most `limit` points; the lowest value of every group, so dips stay visible."""
    step = -(-len(points) // limit) or 1
    return [min(points[i:i + step], key=lambda p: p[1]) for i in range(0, len(points), step)]


def longest_run_h(samples: list[dict]) -> float:
    """Longest time without a reset, in hours."""
    best, start, last = 0.0, 0.0, None
    for s in samples:
        if not s.get("ok"):
            continue
        if last is None or longrun.is_reset(last, s):
            start = s["t"]
        last = s
        best = max(best, s["t"] - start)
    return best / 3600


def summary(name: str, samples: list[dict]) -> dict:
    """What the page shows for one clock."""
    r = longrun.analyse(samples)
    good = [s for s in samples if s.get("ok")]
    last = good[-1] if good else {}
    crashes = sum(why in CRASHES for _, why in r.resets)
    trend = r.heap_slope_kb_day if longest_run_h(samples) >= TREND_AFTER_H else None
    reachable = 100.0 * (r.samples - r.unreachable) / r.samples if r.samples else None
    if not samples:
        state, text = "none", "No data yet"
    elif len(samples) > 1 and not samples[-1].get("ok") and not samples[-2].get("ok"):
        state, text = "critical", "Offline"
    elif not good:
        state, text = "none", "No answer yet"
    elif last.get("safe_mode"):
        state, text = "critical", "Safe mode"
    elif crashes:
        state, text = "critical", f"Crashed {crashes}x"
    elif trend is not None and trend < -2:
        state, text = "warning", "Heap falling"
    elif r.heap_lowest is not None and r.heap_lowest < LOW_HEAP:
        state, text = "warning", "Heap was nearly full"
    elif reachable < 99:
        state, text = "warning", "Often unreachable"
    else:
        state, text = "good", "OK"
    return {
        "name": name, "state": state, "text": text,
        "error": samples[-1].get("error") if samples else None,
        "seen": last.get("t"), "version": last.get("version"), "uptime": last.get("uptime"),
        "resets": [{"t": t, "why": why, "crash": why in CRASHES} for t, why in r.resets],
        "reachable": reachable, "trend": trend,
        "heap": last.get("heap_free"), "heap_lowest": r.heap_lowest,
        "disconnects": r.disconnects, "rssi_avg": r.rssi_avg, "rssi_min": r.rssi_min,
        "points": thin([[s["t"], s["heap_free"]] for s in good if s.get("heap_free")]),
    }


class Recorder:
    def __init__(self, options: dict, data: Path):
        self.every = max(1, int(options.get("every_minutes", 5))) * 60
        self.keep = int(options.get("keep_days", 90)) * 86400
        self.clocks: dict[str, Clock] = {}
        for host in options.get("clocks", []):
            if host.strip() and folder_name(host) not in self.clocks:
                self.clocks[folder_name(host)] = Clock(host, data)

    def _poll(self, clock: Clock) -> None:
        try:
            clock.poll()
        except Exception as e:  # noqa: BLE001 - one clock must not stop the recording
            print(f"{clock.dir.name}: {type(e).__name__}: {e}")

    def run(self) -> None:
        pruned = 0.0
        due = time.monotonic()
        with ThreadPoolExecutor(4) as pool:
            while True:
                list(pool.map(self._poll, self.clocks.values()))
                if time.time() - pruned > 86400:
                    pruned = time.time()
                    for c in self.clocks.values():
                        try:
                            c.prune(pruned - self.keep)
                        except OSError as e:
                            print(f"{c.dir.name}: prune failed: {e}")
                due = max(due + self.every, time.monotonic())
                time.sleep(max(0.0, due - time.monotonic()))

    def report(self, days: float) -> dict:
        now = time.time()
        since = now - days * 86400
        clocks = []
        for name, c in self.clocks.items():
            item = summary(name, c.samples(since))
            item["files"] = sorted((f.name for f in c.dir.iterdir()
                                    if FILE_NAME.fullmatch(f.name)),
                                   key=lambda n: n.split("-", 1)[1], reverse=True)[:20]
            clocks.append(item)
        return {"now": now, "since": since, "every": self.every, "clocks": clocks}


def handler(recorder: Recorder, allow_all: bool) -> type[BaseHTTPRequestHandler]:
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args) -> None:
            pass

        def reply(self, code: int, kind: str, body: bytes, name: str | None = None) -> None:
            self.send_response(code)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            if name:
                self.send_header("Content-Disposition", f'attachment; filename="{name}"')
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self) -> None:
            if not allow_all and self.client_address[0] != INGRESS:
                return self.reply(403, "text/plain", b"only through Home Assistant")
            url = urlparse(self.path)
            parts = [p for p in url.path.split("/") if p]
            if not parts:
                return self.reply(200, "text/html; charset=utf-8",
                                  (HERE / "index.html").read_bytes())
            if parts == ["report.json"]:
                try:
                    days = min(365.0, max(0.1, float(parse_qs(url.query)["days"][0])))
                except (KeyError, ValueError):
                    days = 7.0
                return self.reply(200, "application/json",
                                  json.dumps(recorder.report(days)).encode())
            if len(parts) == 3 and parts[0] == "file" and parts[1] in recorder.clocks \
                    and FILE_NAME.fullmatch(parts[2]):
                path = recorder.clocks[parts[1]].dir / parts[2]
                if path.is_file():
                    if path.suffix == ".txt":
                        return self.reply(200, "text/plain; charset=utf-8", path.read_bytes())
                    return self.reply(200, "application/octet-stream", path.read_bytes(),
                                      f"{parts[1]}-{parts[2]}")
            return self.reply(404, "text/plain", b"not found")

    return Handler


def main() -> int:
    # the arguments are for a test on a PC: options file, data directory
    local = len(sys.argv) == 3
    options_file = Path(sys.argv[1] if local else "/data/options.json")
    data = Path(sys.argv[2] if local else "/config")
    options = json.loads(options_file.read_text(encoding="utf-8"))
    if options.get("password"):
        os.environ["ELEKSTUBE_PASS"] = options["password"]
    recorder = Recorder(options, data)
    print(f"{len(recorder.clocks)} clocks, every {recorder.every // 60} min, data in {data}")
    threading.Thread(target=recorder.run, daemon=True).start()
    address = "127.0.0.1" if local else ""
    ThreadingHTTPServer((address, PORT), handler(recorder, local)).serve_forever()
    return 0


if __name__ == "__main__":
    sys.exit(main())
