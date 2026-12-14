# SPDX-License-Identifier: GPL-3.0-or-later
"""Long-run add-on: sampling into files, resuming, the summary and the file download."""

from __future__ import annotations

import json
import sys
import tempfile
import threading
import unittest
import urllib.error
import urllib.request
from http.server import ThreadingHTTPServer
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools" / "longrun_addon"))
import server  # noqa: E402


def ok(t, uptime, free=150000, reason=3, **extra):
    return {"t": t, "ok": True, "uptime": uptime, "heap_free": free, "heap_min": free - 1000,
            "disconnects": 0, "reset_reason": reason, "wifi": "connected", "rssi": -60,
            "version": "abc", **extra}


BAD = {"ok": False, "error": "timed out"}


class Names(unittest.TestCase):
    def test_folder_name(self):
        for host, name in (("clock-a1.local", "clock-a1"), ("192.0.2.7", "192.0.2.7"),
                           ("http://clock-a1.local:80/", "clock-a1"), ("../x", "clock")):
            self.assertEqual(server.folder_name(host), name)


class Recording(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.data = Path(tmp.name)

    def poll(self, clock, *samples):
        with mock.patch.object(server.longrun, "sample", side_effect=list(samples)), \
                mock.patch.object(server.longrun, "_get", return_value=b"text"), \
                mock.patch("builtins.print"):
            for _ in samples:
                clock.poll()

    def serve(self, recorder, allow_all):
        http = ThreadingHTTPServer(("127.0.0.1", 0), server.handler(recorder, allow_all))
        threading.Thread(target=http.serve_forever, daemon=True).start()
        self.addCleanup(http.server_close)
        self.addCleanup(http.shutdown)
        return f"http://127.0.0.1:{http.server_port}"

    def status(self, url):
        try:
            with urllib.request.urlopen(url) as r:
                return r.status
        except urllib.error.HTTPError as e:
            e.close()
            return e.code

    def test_log_after_a_reset_and_core_dump_once(self):
        c = server.Clock("a.local", self.data)
        dump = {"size": 5, "pc": 1}
        self.poll(c, ok(0, 100), ok(300, 400), ok(600, 20, reason=4, coredump=dump))
        self.assertEqual(len(list(c.dir.glob("log-*.txt"))), 1)
        self.assertEqual(len(list(c.dir.glob("coredump-*.bin"))), 1)
        c = server.Clock("a.local", self.data)  # the add-on starts again: goes on, no new dump
        self.poll(c, ok(900, 320, coredump=dump))
        self.assertEqual([bool(s.get("coredump_file")) for s in c.samples(0)],
                         [False, False, True, False])

    def test_prune(self):
        c = server.Clock("a.local", self.data)
        self.poll(c, ok(0, 100), ok(300, 400), ok(600, 700))
        c.prune(300)
        self.assertEqual([s["t"] for s in c.samples(0)], [300, 600])

    def test_serves_only_known_files(self):
        rec = server.Recorder({"clocks": ["a.local"]}, self.data)
        (rec.clocks["a"].dir / "log-20260101-000000.txt").write_text("hello", encoding="utf-8")
        (rec.clocks["a"].dir / "samples.jsonl").write_text("", encoding="utf-8")
        base = self.serve(rec, True)
        self.assertEqual(self.status(f"{base}/"), 200)
        with urllib.request.urlopen(f"{base}/file/a/log-20260101-000000.txt") as r:
            self.assertEqual(r.read(), b"hello")
        with urllib.request.urlopen(f"{base}/report.json?days=1") as r:
            clock = json.load(r)["clocks"][0]
        self.assertEqual(clock["state"], "none")
        self.assertEqual(clock["files"], ["log-20260101-000000.txt"])
        for bad in ("file/a/samples.jsonl", "file/a/..%2Fx", "file/b/log-1.txt"):
            self.assertEqual(self.status(f"{base}/{bad}"), 404)

    def test_only_ingress(self):
        base = self.serve(server.Recorder({}, self.data), False)
        self.assertEqual(self.status(f"{base}/"), 403)


class Summary(unittest.TestCase):
    def state(self, *samples):
        return server.summary("a", list(samples))["text"]

    def test_states(self):
        self.assertEqual(self.state(), "No data yet")
        self.assertEqual(self.state(ok(0, 10), ok(300, 310)), "OK")
        self.assertEqual(self.state(ok(0, 10), {"t": 300, **BAD}, {"t": 600, **BAD}), "Offline")
        self.assertEqual(self.state(ok(0, 900), ok(300, 5, reason=4)), "Crashed 1x")
        self.assertEqual(self.state(ok(0, 900), ok(300, 5, reason=3)), "OK")

    def test_low_heap(self):
        self.assertEqual(self.state(ok(0, 10, heap_min=508)), "Heap was nearly full")

    def test_trend_needs_two_days(self):
        def run(hours):
            return [ok(h * 3600, h * 3600 + 10, 150000 - h * 200) for h in range(hours + 1)]
        self.assertEqual(self.state(*run(47)), "OK")
        self.assertEqual(self.state(*run(48)), "Heap falling")

    def test_thin_keeps_the_dip(self):
        points = [[t, 100] for t in range(5000)]
        points[2345][1] = 7
        out = server.thin(points)
        self.assertLessEqual(len(out), server.MAX_POINTS)
        self.assertIn([2345, 7], out)


if __name__ == "__main__":
    unittest.main()
