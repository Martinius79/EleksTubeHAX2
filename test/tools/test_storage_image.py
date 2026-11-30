# SPDX-License-Identifier: GPL-3.0-or-later
"""Storage image builder: partition lookup, content round trip, overflow."""

from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

from littlefs import LittleFS, LittleFSError

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import storage_image  # noqa: E402


class StorageImage(unittest.TestCase):
    def test_partition_tables(self):
        for table in sorted((ROOT / "partitions").glob("*.csv")):
            offset, size = storage_image.storage_partition(table)
            self.assertEqual((offset % 4096, size % 4096), (0, 0), table.name)
            self.assertGreater(size, 512 * 1024, table.name)

    def test_round_trip(self):
        with tempfile.TemporaryDirectory() as tmp:
            face = Path(tmp) / "x_135x240.etf"
            face.write_bytes(bytes(range(256)) * 100)
            size = 64 * 4096
            image = storage_image.build_image([face], size)
            self.assertEqual(len(image), size)
            fs = LittleFS(block_size=4096, block_count=64, mount=False)
            fs.context.buffer[:] = image
            fs.mount()
            with fs.open("/faces/x_135x240.etf", "rb") as f:
                self.assertEqual(f.read(), face.read_bytes())

    def test_too_large(self):
        with tempfile.TemporaryDirectory() as tmp:
            face = Path(tmp) / "x_135x240.etf"
            face.write_bytes(bytes(65 * 4096))
            with self.assertRaises(LittleFSError):
                storage_image.build_image([face], 64 * 4096)


if __name__ == "__main__":
    unittest.main()
