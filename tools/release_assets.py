# SPDX-License-Identifier: GPL-3.0-or-later
"""Collect the files of a release and write its manifests (P5.5).

    python tools/release_assets.py --version v0.2.0 --build build --storage out/storage \\
        -o dist/release

Expects build/<variant>/{elekstubehax2.bin, elekstubehax2.elf, merged-binary.bin} for every built
variant and <storage>/storage-<size>-<panel>.bin (tools/storage_image.py --default --size <panel>,
e.g. storage-4MB-80x160.bin). Writes, with names
that stay the same from release to release (so .../releases/latest/download/<name> works):

  elekstubehax2-<variant>.bin           app image: web upload and OTA pull (P5.1, P5.2)
  elekstubehax2-<variant>-factory.bin   complete image from offset 0 (USB, web flasher)
  elekstubehax2-<variant>.elf           decodes core dumps of this build (P5.7)
  storage-<size>-<panel>.bin            LittleFS image with the default faces in one panel size
                                        (P4.8); the variant manifest takes the panel of the
                                        variant's first clock in flasher/clocks.json
  manifest.json                         OTA manifest: version and app image per variant
  webflasher-<variant>.json             ESP Web Tools manifest (P5.4), paths relative to it
  nvs-<board>.bin                       NVS image that selects the board profile (P5.4c)
  webflasher-board-<board>.json         manifest per clock of flasher/clocks.json: factory image,
                                        board NVS image and default faces - a variant serves
                                        several clocks, so the installer stores the profile
  SHA256SUMS
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import re
import shutil
import subprocess
import sys
import tempfile
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from storage_image import storage_partition  # noqa: E402

PROJECT = "elekstubehax2"
CHIP_FAMILY = {"esp32": "ESP32", "esp32s2": "ESP32-S2", "esp32s3": "ESP32-S3",
               "esp32c3": "ESP32-C3"}


def variant_info(variant_file: Path) -> dict:
    """Chip, partition table and declared variant name of variants/<name>.sdkconfig."""
    text = variant_file.read_text(encoding="utf-8")
    table = re.search(r'^CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="([^"]+)"', text, re.M)
    name = re.search(r'^CONFIG_APP_VARIANT="([^"]*)"', text, re.M)
    if not table:
        raise ValueError(f"{variant_file}: no partition table")
    chip = variant_file.stem.split("-", 1)[0]
    if chip not in CHIP_FAMILY:
        raise ValueError(f"{variant_file}: unknown chip {chip}")
    return {"chip": chip, "table": table.group(1), "app_variant": name.group(1) if name else "",
            "flash": Path(table.group(1)).stem}


def partition(table: Path, name: str) -> tuple[int, int]:
    """(offset, size) of partition `name` of a partition table CSV."""
    with table.open(encoding="utf-8") as f:
        for row in csv.reader(line for line in f if not line.lstrip().startswith("#")):
            cells = [c.strip() for c in row]
            if cells and cells[0] == name:
                return int(cells[3], 0), int(cells[4], 0)
    raise ValueError(f"{table}: no {name} partition")


def board_nvs_image(board: str, size: int, out: Path) -> None:
    """NVS partition image with namespace "board", key "profile" = `board` (components/board,
    board_nvs.c), made by ESP-IDF's NVS partition generator."""
    if not re.fullmatch(r"[a-z0-9_]{1,23}", board):
        raise ValueError(f"bad board id {board!r}")
    with tempfile.TemporaryDirectory() as tmp:
        src = Path(tmp) / "board.csv"
        src.write_text(f"key,type,encoding,value\nboard,namespace,,\nprofile,data,string,{board}\n",
                       encoding="utf-8")
        subprocess.run([sys.executable, "-m", "esp_idf_nvs_partition_gen", "generate", str(src),
                        str(out), hex(size)], check=True, capture_output=True)


def load_clocks(path: Path = ROOT / "flasher" / "clocks.json") -> list[dict]:
    return json.loads(path.read_text(encoding="utf-8"))["clocks"]


DEFAULT_PANEL = "135x240"


def variant_panel(variant: str, clocks: list[dict]) -> str:
    """Panel size of the storage image in a variant's own manifest: that of its first clock."""
    return next((c["panel"] for c in clocks if c["variant"] == variant), DEFAULT_PANEL)


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def ota_manifest(version: str, apps: dict[str, Path], published: str) -> dict:
    """OTA manifest: the firmware compares `version` and fetches variants[<its variant>].app
    from the same release."""
    return {
        "project": PROJECT,
        "version": version,
        "published": published,
        "variants": {v: {"app": p.name, "size": p.stat().st_size, "sha256": sha256(p)}
                     for v, p in sorted(apps.items())},
    }


def web_flasher_manifest(version: str, chip: str, factory: str, storage: str | None,
                         storage_offset: int | None, nvs: tuple[str, int] | None = None) -> dict:
    """ESP Web Tools manifest for one variant: the factory image and, if any, the storage. With
    `nvs` (file, offset) the board NVS image follows the factory image, which leaves the NVS
    region erased."""
    parts = [{"path": factory, "offset": 0}]
    if nvs:
        parts.append({"path": nvs[0], "offset": nvs[1]})
    if storage and storage_offset is not None:
        parts.append({"path": storage, "offset": storage_offset})
    return {
        "name": "EleksTubeHAX2",
        "version": version,
        "new_install_prompt_erase": True,
        "builds": [{"chipFamily": CHIP_FAMILY[chip], "parts": parts}],
    }


def collect(version: str, build: Path, storage: Path, out: Path,
            variants_dir: Path = ROOT / "variants", clocks: list[dict] | None = None) -> list[Path]:
    clocks = load_clocks() if clocks is None else clocks
    out.mkdir(parents=True, exist_ok=True)
    written: list[Path] = []
    apps: dict[str, Path] = {}

    def copy(src: Path, name: str) -> Path:
        dst = out / name
        shutil.copyfile(src, dst)
        written.append(dst)
        return dst

    for vfile in sorted(variants_dir.glob("*.sdkconfig")):
        variant = vfile.stem
        bdir = build / variant
        needed = [bdir / f"{PROJECT}.bin", bdir / f"{PROJECT}.elf", bdir / "merged-binary.bin"]
        if not all(p.exists() for p in needed):
            print(f"skipping {variant}: not built (needs build and merge-bin)")
            continue
        info = variant_info(vfile)
        if info["app_variant"] != variant:
            raise ValueError(f"{vfile}: CONFIG_APP_VARIANT is {info['app_variant']!r}")
        apps[variant] = copy(bdir / f"{PROJECT}.bin", f"{PROJECT}-{variant}.bin")
        copy(bdir / f"{PROJECT}.elf", f"{PROJECT}-{variant}.elf")
        factory = copy(bdir / "merged-binary.bin", f"{PROJECT}-{variant}-factory.bin")
        st_offset = storage_partition(ROOT / info["table"])[0]

        def storage_file(panel: str) -> str | None:
            name = f"storage-{info['flash']}-{panel}.bin"
            if not (storage / name).exists():
                return None
            if not (out / name).exists():
                copy(storage / name, name)
            return name

        st_file = storage_file(variant_panel(variant, clocks))
        wf = out / f"webflasher-{variant}.json"
        wf.write_text(json.dumps(web_flasher_manifest(version, info["chip"], factory.name,
                                                      st_file, st_offset), indent=2) + "\n",
                      encoding="utf-8")
        written.append(wf)
        nvs_offset, nvs_size = partition(ROOT / info["table"], "nvs")
        for clock in clocks:
            board = clock.get("board")
            if not board or not clock.get("supported") or clock["variant"] != variant:
                continue
            nvs = out / f"nvs-{board}.bin"
            board_nvs_image(board, nvs_size, nvs)
            written.append(nvs)
            bf = out / f"webflasher-board-{board}.json"
            bf.write_text(json.dumps(web_flasher_manifest(version, info["chip"], factory.name,
                                                          storage_file(clock["panel"]), st_offset,
                                                          (nvs.name, nvs_offset)), indent=2)
                          + "\n", encoding="utf-8")
            written.append(bf)
    if not apps:
        raise ValueError("no variant was built")
    published = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    man = out / "manifest.json"
    man.write_text(json.dumps(ota_manifest(version, apps, published), indent=2) + "\n",
                   encoding="utf-8")
    written.append(man)
    sums = out / "SHA256SUMS"
    sums.write_text("".join(f"{sha256(p)}  {p.name}\n" for p in sorted(written)),
                    encoding="utf-8")
    written.append(sums)
    return written


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--version", required=True, help="release tag, e.g. v0.2.0")
    ap.add_argument("--build", type=Path, default=ROOT / "build")
    ap.add_argument("--storage", type=Path, required=True,
                    help="directory with storage-<size>-<panel>.bin")
    ap.add_argument("-o", "--out", type=Path, required=True)
    a = ap.parse_args(argv)
    files = collect(a.version, a.build, a.storage, a.out)
    for f in files:
        print(f"{f.stat().st_size:>9}  {f.name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
