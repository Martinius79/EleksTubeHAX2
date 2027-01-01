# SPDX-License-Identifier: GPL-3.0-or-later
"""Assemble the web installer site for GitHub Pages (P5.4).

    python tools/flasher_site.py --release dist/release -o _site

Takes the release files of tools/release_assets.py (webflasher-<variant>.json and the files they
name) and the page in flasher/, and writes a static site:

  index.html, *.js, style.css, clocks.json         the page (flasher/)
  vendor/esp-web-tools/                            ESP Web Tools (npm package, flasher/node_modules)
  vendor/esptool-js/                               esptool-js, for backup and restore (P5.11)
  firmware/index.json                              version and the variants with a manifest
  firmware/webflasher-<variant>.json + images      copied, because the browser loads the images
  firmware/webflasher-board-<board>.json + images  per clock: also stores its board profile (P5.4c)
                                                   from the page's own origin (GitHub release
                                                   downloads have no CORS headers)
"""

from __future__ import annotations

import argparse
import json
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PAGE = ROOT / "flasher"
PAGE_FILES = ["index.html", "flasher.js", "backup.js", "flash-io.js", "style.css", "clocks.json"]
WEB_TOOLS = PAGE / "node_modules" / "esp-web-tools"
ESPTOOL = PAGE / "node_modules" / "esptool-js"
ESPTOOL_FILES = ["bundle.js", "lib/md5.js", "LICENSE"]


def build_site(release: Path, out: Path, web_tools: Path = WEB_TOOLS, page: Path = PAGE,
               esptool: Path = ESPTOOL) -> dict:
    """Write the site to `out` (emptied first); returns firmware/index.json."""
    manifest = json.loads((release / "manifest.json").read_text(encoding="utf-8"))
    bundle = web_tools / "dist" / "web"
    if not (bundle / "install-button.js").exists():
        raise FileNotFoundError(f"{bundle}: ESP Web Tools missing (npm ci --prefix flasher)")
    for name in ESPTOOL_FILES:
        if not (esptool / name).exists():
            raise FileNotFoundError(f"{esptool / name}: missing (npm ci --prefix flasher)")
    if out.exists():
        shutil.rmtree(out)
    fw = out / "firmware"
    fw.mkdir(parents=True)
    for name in PAGE_FILES:
        shutil.copyfile(page / name, out / name)
    shutil.copytree(bundle, out / "vendor" / "esp-web-tools")
    shutil.copyfile(web_tools / "LICENSE", out / "vendor" / "esp-web-tools" / "LICENSE")
    (out / "vendor" / "esptool-js").mkdir()
    for name in ESPTOOL_FILES:
        shutil.copyfile(esptool / name, out / "vendor" / "esptool-js" / Path(name).name)
    (out / ".nojekyll").write_text("", encoding="utf-8")

    variants, boards = [], []
    for wf in sorted(release.glob("webflasher-*.json")):
        variant = wf.stem.removeprefix("webflasher-")
        data = json.loads(wf.read_text(encoding="utf-8"))
        build = data["builds"][0]
        for part in build["parts"]:
            name = part["path"]
            if "/" in name or "\\" in name or name.startswith("."):
                raise ValueError(f"{wf.name}: part {name!r} is not a plain file name")
            if not (fw / name).exists():
                shutil.copyfile(release / name, fw / name)
        shutil.copyfile(wf, fw / wf.name)
        if variant.startswith("board-"):
            boards.append({"board": variant.removeprefix("board-"), "manifest": wf.name,
                           "chip": build["chipFamily"]})
        else:
            variants.append({"variant": variant, "manifest": wf.name,
                             "chip": build["chipFamily"]})
    if not variants:
        raise ValueError(f"{release}: no webflasher-*.json")
    index = {"version": manifest["version"], "published": manifest.get("published", ""),
             "variants": variants, "boards": boards}
    (fw / "index.json").write_text(json.dumps(index, indent=2) + "\n", encoding="utf-8")

    clocks = json.loads((page / "clocks.json").read_text(encoding="utf-8"))["clocks"]
    built = {v["variant"] for v in variants}
    with_board = {b["board"] for b in boards}
    for c in clocks:
        if c["supported"] and c["variant"] not in built:
            print(f"warning: {c['name']}: no image for {c['variant']} in this release",
                  file=sys.stderr)
        elif c["supported"] and c.get("board") and c["board"] not in with_board:
            print(f"warning: {c['name']}: no board manifest, the clock keeps the variant default",
                  file=sys.stderr)
    return index


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--release", type=Path, required=True, help="output of release_assets.py")
    ap.add_argument("-o", "--out", type=Path, required=True)
    ap.add_argument("--web-tools", type=Path, default=WEB_TOOLS,
                    help="esp-web-tools package directory")
    a = ap.parse_args(argv)
    index = build_site(a.release, a.out, a.web_tools)
    print(f"{a.out}: firmware {index['version']}, "
          f"{', '.join(v['variant'] for v in index['variants'])}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
