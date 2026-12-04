# SPDX-License-Identifier: GPL-3.0-or-later
"""Release assets: variant files, OTA and web flasher manifests, collected files."""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import release_assets  # noqa: E402


class ReleaseAssets(unittest.TestCase):
    def test_every_variant_declares_its_name(self):
        for vfile in sorted((ROOT / "variants").glob("*.sdkconfig")):
            info = release_assets.variant_info(vfile)
            self.assertEqual(info["app_variant"], vfile.stem, vfile.name)
            self.assertTrue((ROOT / info["table"]).exists(), vfile.name)

    def test_collect(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            vdir = tmp / "variants"
            vdir.mkdir()
            (vdir / "esp32-8MB-dio.sdkconfig").write_text(
                'CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions/8MB.csv"\n'
                'CONFIG_APP_VARIANT="esp32-8MB-dio"\n', encoding="utf-8")
            (vdir / "esp32s3-8MB.sdkconfig").write_text(  # not built: skipped
                'CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions/8MB.csv"\n'
                'CONFIG_APP_VARIANT="esp32s3-8MB"\n', encoding="utf-8")
            b = tmp / "build" / "esp32-8MB-dio"
            b.mkdir(parents=True)
            (b / "elekstubehax2.bin").write_bytes(b"app" * 100)
            (b / "elekstubehax2.elf").write_bytes(b"elf")
            (b / "merged-binary.bin").write_bytes(b"factory")
            st = tmp / "storage"
            st.mkdir()
            (st / "storage-8MB.bin").write_bytes(b"lfs")
            out = tmp / "out"
            files = release_assets.collect("v1.2.3", tmp / "build", st, out, vdir)
            names = sorted(f.name for f in files)
            self.assertEqual(names, sorted([
                "elekstubehax2-esp32-8MB-dio.bin", "elekstubehax2-esp32-8MB-dio.elf",
                "elekstubehax2-esp32-8MB-dio-factory.bin", "storage-8MB.bin",
                "webflasher-esp32-8MB-dio.json", "manifest.json", "SHA256SUMS"]))
            man = json.loads((out / "manifest.json").read_text(encoding="utf-8"))
            self.assertEqual(man["version"], "v1.2.3")
            app = man["variants"]["esp32-8MB-dio"]
            self.assertEqual((app["app"], app["size"]), ("elekstubehax2-esp32-8MB-dio.bin", 300))
            self.assertEqual(len(app["sha256"]), 64)
            wf = json.loads((out / "webflasher-esp32-8MB-dio.json").read_text(encoding="utf-8"))
            parts = wf["builds"][0]["parts"]
            self.assertEqual(wf["builds"][0]["chipFamily"], "ESP32")
            self.assertEqual(parts[0], {"path": "elekstubehax2-esp32-8MB-dio-factory.bin",
                                        "offset": 0})
            self.assertEqual(parts[1], {"path": "storage-8MB.bin", "offset": 0x610000})
            sums = (out / "SHA256SUMS").read_text(encoding="utf-8")
            self.assertIn("  manifest.json\n", sums)
            self.assertNotIn("SHA256SUMS", sums)

    def test_variant_name_mismatch_is_an_error(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            vdir = tmp / "variants"
            vdir.mkdir()
            (vdir / "esp32-4MB.sdkconfig").write_text(
                'CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions/4MB.csv"\n'
                'CONFIG_APP_VARIANT="esp32-8MB"\n', encoding="utf-8")
            b = tmp / "build" / "esp32-4MB"
            b.mkdir(parents=True)
            for n in ("elekstubehax2.bin", "elekstubehax2.elf", "merged-binary.bin"):
                (b / n).write_bytes(b"x")
            with self.assertRaises(ValueError):
                release_assets.collect("v1", tmp / "build", tmp, tmp / "out", vdir)


if __name__ == "__main__":
    unittest.main()
