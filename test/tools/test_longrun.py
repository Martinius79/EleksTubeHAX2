# SPDX-License-Identifier: GPL-3.0-or-later
"""Long-run report: resets, heap trend within runs, disconnect counting, unreachable samples."""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import longrun  # noqa: E402

DAY = 86400


def ok(t, uptime, free, disc=0, reason=3, low=None, rssi=-60, **extra):
    return {"t": t, "ok": True, "uptime": uptime, "heap_free": free,
            "heap_min": low if low is not None else free - 1000, "disconnects": disc,
            "reset_reason": reason, "wifi": "connected", "rssi": rssi, "version": "abc",
            **extra}


class Report(unittest.TestCase):
    def test_empty(self):
        self.assertEqual(longrun.format_report(longrun.analyse([])), "no samples")

    def test_resets_and_unreachable(self):
        s = [ok(0, 100, 150000), ok(60, 160, 150000),
             {"t": 120, "ok": False, "error": "timed out"},
             ok(180, 20, 151000, reason=4, coredump_file="coredump-x.bin"),
             ok(240, 80, 151000)]
        r = longrun.analyse(s)
        self.assertEqual(r.samples, 5)
        self.assertEqual(r.unreachable, 1)
        self.assertEqual(r.resets, [(180, "panic")])
        self.assertEqual(r.coredumps, ["coredump-x.bin"])
        text = longrun.format_report(r)
        self.assertIn("Resets: 1", text)
        self.assertIn("panic", text)
        self.assertIn("Reachable: 80.0 %", text)

    def test_reset_with_a_higher_uptime(self):
        # restarted right after the first sample: the uptime still grew, but by too little
        r = longrun.analyse([ok(0, 100, 150000), ok(300, 290, 150000, reason=6)])
        self.assertEqual(r.resets, [(300, "task watchdog")])
        r = longrun.analyse([ok(0, 100, 150000), ok(300, 395, 150000)])  # only drift
        self.assertEqual(r.resets, [])

    def test_heap_trend_ignores_jumps_at_resets(self):
        # a leak of 1 KB per hour inside each run; the reset restores the heap
        s = [ok(h * 3600, h * 3600 + 10, 150000 - h * 1024) for h in range(10)]
        s += [ok((10 + h) * 3600, h * 3600 + 10, 150000 - h * 1024) for h in range(10)]
        r = longrun.analyse(s)
        self.assertAlmostEqual(r.heap_slope_kb_day, -24.0, places=3)
        self.assertEqual(len(r.resets), 1)

    def test_flat_heap(self):
        r = longrun.analyse([ok(t, t + 5, 150000) for t in range(0, DAY, 3600)])
        self.assertAlmostEqual(r.heap_slope_kb_day, 0.0)
        self.assertEqual(r.heap_lowest, 149000)

    def test_disconnects_across_resets(self):
        s = [ok(0, 10, 1, disc=0), ok(60, 70, 1, disc=2), ok(120, 130, 1, disc=3),
             ok(180, 5, 1, disc=1),  # reset: the counter starts again; 1 since the start
             ok(240, 65, 1, disc=1)]
        self.assertEqual(longrun.analyse(s).disconnects, 4)

    def test_load_skips_cut_lines(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "samples.jsonl"
            path.write_text(json.dumps(ok(0, 1, 2)) + "\n{\"t\": 6\n", encoding="utf-8")
            self.assertEqual(len(longrun.load(Path(tmp))), 1)


if __name__ == "__main__":
    unittest.main()
