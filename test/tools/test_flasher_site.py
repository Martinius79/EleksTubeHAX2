# SPDX-License-Identifier: GPL-3.0-or-later
"""Web installer site: page files, vendored ESP Web Tools, firmware index and copied images."""

from __future__ import annotations

import json
import re
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import flasher_site  # noqa: E402
import release_assets  # noqa: E402


def fake_web_tools(base: Path) -> Path:
    pkg = base / "esp-web-tools"
    (pkg / "dist" / "web").mkdir(parents=True)
    (pkg / "dist" / "web" / "install-button.js").write_text("// bundle", encoding="utf-8")
    (pkg / "dist" / "web" / "chunk-1.js").write_text("// chunk", encoding="utf-8")
    (pkg / "LICENSE").write_text("Apache-2.0", encoding="utf-8")
    return pkg


def fake_esptool(base: Path) -> Path:
    pkg = base / "esptool-js"
    (pkg / "lib").mkdir(parents=True)
    for name in flasher_site.ESPTOOL_FILES:
        (pkg / name).write_text(name, encoding="utf-8")
    return pkg


def fake_release(base: Path) -> Path:
    rel = base / "release"
    rel.mkdir()
    (rel / "manifest.json").write_text(json.dumps({"version": "v1.0.0", "published": "x"}),
                                       encoding="utf-8")
    for variant, chip, size in (("esp32-8MB-dio", "esp32", "8MB"), ("esp32-4MB", "esp32", "4MB")):
        factory = f"elekstubehax2-{variant}-factory.bin"
        (rel / factory).write_bytes(variant.encode())
        (rel / f"storage-{size}.bin").write_bytes(b"lfs")
        wf = release_assets.web_flasher_manifest("v1.0.0", chip, factory, f"storage-{size}.bin",
                                                 0x10000)
        (rel / f"webflasher-{variant}.json").write_text(json.dumps(wf), encoding="utf-8")
    (rel / "nvs-elekstube.bin").write_bytes(b"nvs")
    wf = release_assets.web_flasher_manifest("v1.0.0", "esp32",
                                             "elekstubehax2-esp32-4MB-factory.bin",
                                             "storage-4MB.bin", 0x10000,
                                             ("nvs-elekstube.bin", 0xA000))
    (rel / "webflasher-board-elekstube.json").write_text(json.dumps(wf), encoding="utf-8")
    return rel


class FlasherSite(unittest.TestCase):
    def test_site(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            out = tmp / "site"
            out.mkdir()
            (out / "stale.txt").write_text("old", encoding="utf-8")
            index = flasher_site.build_site(fake_release(tmp), out, fake_web_tools(tmp),
                                            esptool=fake_esptool(tmp))
            self.assertEqual(index["version"], "v1.0.0")
            self.assertEqual([v["variant"] for v in index["variants"]],
                             ["esp32-4MB", "esp32-8MB-dio"])
            self.assertEqual(index["variants"][1],
                             {"variant": "esp32-8MB-dio",
                              "manifest": "webflasher-esp32-8MB-dio.json", "chip": "ESP32"})
            self.assertEqual(index["boards"], [{"board": "elekstube",
                                                "manifest": "webflasher-board-elekstube.json",
                                                "chip": "ESP32"}])
            self.assertFalse((out / "stale.txt").exists())
            for name in flasher_site.PAGE_FILES + [".nojekyll"]:
                self.assertTrue((out / name).exists(), name)
            self.assertTrue((out / "vendor/esp-web-tools/install-button.js").exists())
            self.assertTrue((out / "vendor/esp-web-tools/chunk-1.js").exists())
            self.assertTrue((out / "vendor/esp-web-tools/LICENSE").exists())
            for name in ("bundle.js", "md5.js", "LICENSE"):
                self.assertTrue((out / "vendor/esptool-js" / name).exists(), name)
            fw = out / "firmware"
            self.assertEqual(json.loads((fw / "index.json").read_text(encoding="utf-8")), index)
            # every file a manifest names sits next to it (paths are relative to the manifest)
            for v in index["variants"] + index["boards"]:
                wf = json.loads((fw / v["manifest"]).read_text(encoding="utf-8"))
                for part in wf["builds"][0]["parts"]:
                    self.assertTrue((fw / part["path"]).exists(), part["path"])

    def test_page_refers_to_the_vendored_bundle(self):
        html = (ROOT / "flasher" / "index.html").read_text(encoding="utf-8")
        self.assertIn('src="vendor/esp-web-tools/install-button.js"', html)
        # every module the page loads is part of the site
        modules = re.findall(r'src="([^"]+)"', html)
        for name in ("backup.js", "flash-io.js"):
            text = (ROOT / "flasher" / name).read_text(encoding="utf-8")
            modules += re.findall(r"from '\./([^']+)'", text)
        vendored = {f"vendor/esptool-js/{Path(n).name}" for n in flasher_site.ESPTOOL_FILES}
        for name in modules:
            self.assertIn(name, {*flasher_site.PAGE_FILES, *vendored,
                                 "vendor/esp-web-tools/install-button.js"})
        clocks = json.loads((ROOT / "flasher" / "clocks.json").read_text(encoding="utf-8"))
        variants = {p.stem for p in (ROOT / "variants").glob("*.sdkconfig")}
        for c in clocks["clocks"]:
            self.assertIn(c["variant"], variants, c["name"])
            if "connect" in c:
                self.assertTrue(clocks["notes"][c["connect"]]["text"], c["name"])
                self.assertTrue(clocks["notes"][c["connect"]]["after"], c["name"])

    def test_part_outside_the_release_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            rel = fake_release(tmp)
            wf = rel / "webflasher-esp32-4MB.json"
            data = json.loads(wf.read_text(encoding="utf-8"))
            data["builds"][0]["parts"][0]["path"] = "../secret.bin"
            wf.write_text(json.dumps(data), encoding="utf-8")
            with self.assertRaises(ValueError):
                flasher_site.build_site(rel, tmp / "site", fake_web_tools(tmp),
                                        esptool=fake_esptool(tmp))

    def test_missing_web_tools(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            with self.assertRaises(FileNotFoundError):
                flasher_site.build_site(fake_release(tmp), tmp / "site", tmp / "nothing")
            with self.assertRaises(FileNotFoundError):
                flasher_site.build_site(tmp / "release", tmp / "site", fake_web_tools(tmp),
                                        esptool=tmp / "nothing")


if __name__ == "__main__":
    unittest.main()
