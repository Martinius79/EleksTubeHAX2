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
        rendered: dict[tuple, dict[str, bytes]] = {}

        def render(names, sizes=None, letters=True):  # render each panel size once
            out = {}
            for size in sizes:
                key = (size, letters)
                if key not in rendered:
                    rendered[key] = real_render(storage_image.DEFAULT_PRESETS, [size], letters)
                out.update({n: d for n, d in rendered[key].items()
                            if n.rsplit("_", 1)[0] in names})
            return out

        real_render = storage_image.render_presets
        storage_image.render_presets = render
        try:
            chosen = {}
            for table in sorted((ROOT / "partitions").glob("*.csv")):
                _, size = storage_image.storage_partition(table)
                for panel in [(135, 240), (80, 160)]:
                    what = f"{table.name} {panel}"
                    extra = storage_image.default_faces(size, [panel])
                    self.assertTrue(all(n.endswith(f"_{panel[0]}x{panel[1]}.etf")
                                        for n in extra), what)  # only the clock's panel size
                    image = storage_image.build_image([], size, extra)
                    fs = LittleFS(block_size=4096, block_count=size // 4096, mount=False)
                    fs.context.buffer[:] = image
                    fs.mount()
                    self.assertEqual(sorted(fs.listdir("/faces")), sorted(extra), what)
                    name = sorted(extra)[0]
                    with fs.open(f"/faces/{name}", "rb") as f:
                        self.assertEqual(f.read(), extra[name])
                    used = sum(len(d) for d in extra.values())
                    # room for own uploads on every layout
                    self.assertGreater(size - used, 184 * 1024, what)
                    chosen[(table.stem, panel)] = {n.rsplit("_", 1)[0] for n in extra}
        finally:
            storage_image.render_presets = real_render
        full, small = set(storage_image.DEFAULT_PRESETS), set(storage_image.DEFAULT_PRESETS_SMALL)
        self.assertEqual(chosen[("4MB", (135, 240))], small)
        self.assertEqual(chosen[("4MB", (80, 160))], full)
        self.assertEqual(chosen[("8MB", (135, 240))], full)
        self.assertEqual(chosen[("16MB", (135, 240))], full)

    def test_default_sets(self):
        self.assertNotIn("minimal", storage_image.DEFAULT_PRESETS)  # embedded (D-021)
        self.assertEqual(storage_image.DEFAULT_PRESETS[0], "nixie-glow")  # default clock.face
        self.assertIn("varisymbol", storage_image.DEFAULT_PRESETS_SMALL)
        self.assertLessEqual(set(storage_image.DEFAULT_PRESETS_SMALL),
                             set(storage_image.DEFAULT_PRESETS))
        config = (ROOT / "components" / "config" / "config_items.c").read_text(encoding="utf-8")
        self.assertRegex(config, r'"clock\.face",[^\n]*"nixie-glow"')

    def test_panel_sizes(self):
        self.assertEqual(storage_image.parse_size("80x160"), (80, 160))
        for bad in ("80", "x160", "80x", "80*160"):
            with self.assertRaises(ValueError):
                storage_image.parse_size(bad)
        with self.assertRaises(ValueError):
            storage_image.render_presets(["nixie-glow"], [(64, 64)])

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
