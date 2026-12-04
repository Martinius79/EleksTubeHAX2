# SPDX-License-Identifier: GPL-3.0-or-later
"""Storage image builder: partition lookup, content round trip, overflow."""

from __future__ import annotations

import random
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

    def test_default_content_fits_every_table(self):
        extra = storage_image.render_presets(storage_image.DEFAULT_PRESETS)
        self.assertEqual(len(extra), 2 * len(storage_image.DEFAULT_PRESETS))  # both panel sizes
        smallest = min(storage_image.storage_partition(t)[1]
                       for t in (ROOT / "partitions").glob("*.csv"))
        image = storage_image.build_image([], smallest, extra)
        fs = LittleFS(block_size=4096, block_count=smallest // 4096, mount=False)
        fs.context.buffer[:] = image
        fs.mount()
        self.assertEqual(sorted(fs.listdir("/faces")), sorted(extra))
        name = sorted(extra)[0]
        with fs.open(f"/faces/{name}", "rb") as f:
            self.assertEqual(f.read(), extra[name])

    def test_trimmed_image_mounts_over_old_flash_content(self):
        extra = {"a_80x160.etf": bytes(range(256)) * 40, "b_80x160.etf": b"x" * 5000}
        size = 128 * 4096
        full = storage_image.build_image([], size, extra)
        short = storage_image.trim(full)
        self.assertLess(len(short), len(full) // 2)
        self.assertEqual(len(short) % 4096, 0)
        flash = bytearray(random.Random(1).randbytes(size))  # whatever was there before
        flash[:len(short)] = short
        fs = LittleFS(block_size=4096, block_count=128, mount=False)
        fs.context.buffer[:] = flash
        fs.mount()
        for name, data in extra.items():
            with fs.open(f"/faces/{name}", "rb") as f:
                self.assertEqual(f.read(), data)
        with fs.open("/faces/new.etf", "wb") as f:  # writing still works
            f.write(b"y" * 20000)
        with fs.open("/faces/new.etf", "rb") as f:
            self.assertEqual(f.read(), b"y" * 20000)

    def test_unknown_preset(self):
        with self.assertRaises(ValueError):
            storage_image.render_presets(["no-such-face"])

    def test_too_large(self):
        with tempfile.TemporaryDirectory() as tmp:
            face = Path(tmp) / "x_135x240.etf"
            face.write_bytes(bytes(65 * 4096))
            with self.assertRaises(LittleFSError):
                storage_image.build_image([face], 64 * 4096)


if __name__ == "__main__":
    unittest.main()
