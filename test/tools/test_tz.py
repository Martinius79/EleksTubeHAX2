# SPDX-License-Identifier: GPL-3.0-or-later
"""The generated time zone table must match the pinned tzdata package and be valid POSIX TZ.

Run: python -m unittest discover -s test/tools -v
"""

from __future__ import annotations

import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "tz"))
import gen_tz_table  # noqa: E402

# std offset [dst [offset] [,rule,rule]] with names either alphabetic or <quoted>
NAME = r"(?:[A-Za-z]{3,}|<[+\-0-9A-Za-z]{3,}>)"
OFFSET = r"[+-]?\d{1,2}(?::\d{2}){0,2}"
RULE = r"(?:M\d{1,2}\.\d\.\d|J?\d{1,3})(?:/[+-]?\d{1,3}(?::\d{2}){0,2})?"
POSIX = re.compile(rf"^{NAME}{OFFSET}(?:{NAME}(?:{OFFSET})?(?:,{RULE},{RULE})?)?$")


class TzTable(unittest.TestCase):
    def test_committed_table_up_to_date(self):
        committed = (ROOT / "components" / "timekeeping" / "tz_table.c").read_text("utf-8")
        self.assertEqual(gen_tz_table.generate(), committed,
                         "run tools/tz/gen_tz_table.py (tzdata pinned in requirements.txt)")

    def test_every_entry_is_valid_posix_tz(self):
        text = (ROOT / "components" / "timekeeping" / "tz_table.c").read_text("utf-8")
        entries = re.findall(r'\{"([^"]+)", "([^"]+)"\}', text)
        self.assertGreater(len(entries), 500)
        for name, posix in entries:
            with self.subTest(zone=name):
                self.assertRegex(posix, POSIX)


if __name__ == "__main__":
    unittest.main()
