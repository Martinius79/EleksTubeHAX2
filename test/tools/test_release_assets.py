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
            (st / "storage-8MB-135x240.bin").write_bytes(b"lfs")
            (st / "storage-8MB-80x160.bin").write_bytes(b"small")
            out = tmp / "out"
            clocks = [{"variant": "esp32-8MB-dio", "board": "ipstube_gen1", "panel": "135x240",
                       "supported": True},
                      {"variant": "esp32-8MB-dio", "board": "small", "panel": "80x160",
                       "supported": True},
                      {"variant": "esp32-8MB-dio", "board": "other", "panel": "135x240",
                       "supported": False},
                      {"variant": "esp32s3-8MB", "board": "ipstube_s3", "panel": "135x240",
                       "supported": True}]
            files = release_assets.collect("v1.2.3", tmp / "build", st, out, vdir, clocks)
            names = sorted(f.name for f in files)
            self.assertEqual(names, sorted([
                "elekstubehax2-esp32-8MB-dio.bin", "elekstubehax2-esp32-8MB-dio.elf",
                "elekstubehax2-esp32-8MB-dio-factory.bin", "storage-8MB-135x240.bin",
                "storage-8MB-80x160.bin", "webflasher-esp32-8MB-dio.json",
                "nvs-ipstube_gen1.bin", "webflasher-board-ipstube_gen1.json", "nvs-small.bin",
                "webflasher-board-small.json", "manifest.json", "SHA256SUMS"]))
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
            self.assertEqual(parts[1], {"path": "storage-8MB-135x240.bin", "offset": 0x610000})
            bf = json.loads((out / "webflasher-board-ipstube_gen1.json").read_text(
                encoding="utf-8"))
            self.assertEqual(bf["builds"][0]["parts"], [
                parts[0], {"path": "nvs-ipstube_gen1.bin", "offset": 0xA000}, parts[1]])
            sf = json.loads((out / "webflasher-board-small.json").read_text(encoding="utf-8"))
            self.assertEqual(sf["builds"][0]["parts"][2],
                             {"path": "storage-8MB-80x160.bin", "offset": 0x610000})
            nvs = (out / "nvs-ipstube_gen1.bin").read_bytes()
            self.assertEqual(len(nvs), 0x4000)
            self.assertIn(b"board", nvs)
            self.assertIn(b"profile", nvs)
            self.assertIn(b"ipstube_gen1", nvs)
            sums = (out / "SHA256SUMS").read_text(encoding="utf-8")
            self.assertIn("  manifest.json\n", sums)
            self.assertNotIn("SHA256SUMS", sums)

    def test_bad_board_id_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaises(ValueError):
                release_assets.board_nvs_image("x,y", 0x4000, Path(tmp) / "nvs.bin")

    def test_clocks_name_real_boards(self):
        board_c = (ROOT / "components" / "board" / "board.c").read_text(encoding="utf-8")
        variants = {p.stem for p in (ROOT / "variants").glob("*.sdkconfig")}
        for c in release_assets.load_clocks():
            self.assertIn(f'.id = "{c["board"]}"', board_c, c["name"])
            # the panel size of the profile (up to the next profile)
            profile = board_c.split(f'.id = "{c["board"]}"', 1)[1].split(".id = ", 1)[0]
            small = ".width = 80, .height = 160" in profile
            self.assertEqual(c["panel"], "80x160" if small else "135x240", c["name"])
            self.assertIn(c["variant"], variants, c["name"])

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
