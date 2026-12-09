# SPDX-License-Identifier: GPL-3.0-or-later
"""Build a LittleFS image for the `storage` partition from .etf clock faces.

    python tools/storage_image.py partitions/8MB.csv out/storage.bin out/faces/*_135x240.etf
    python tools/storage_image.py partitions/8MB.csv out/storage.bin --preset nixie-glow

`--preset` renders a facegen preset in every display size (repeatable); this is how the initial
image of a release gets its faces. The image has exactly the size of the partition in the given
partition table (with `--trim` without the erased blocks at its end, so it flashes faster; LittleFS
erases every block before it writes it, so old flash content behind it does no harm); the tool
prints the flash offset. Files land in /faces. Files that do not fit are an error.
"""

from __future__ import annotations

import argparse
import csv
import glob
import sys
from pathlib import Path

from littlefs import LittleFS, LittleFSError

BLOCK_SIZE = 4096  # flash sector, fixed in joltwallet/littlefs
# Initial storage content of a release (P4.8), chosen by the user; `minimal` is embedded in the
# app (D-021). Every preset goes in in both panel sizes, because one image variant serves clocks
# with either size. The full set needs ~1.5 MB, so 4 MB layouts (896 KB) get a smaller set that
# leaves room for own uploads.
DEFAULT_PRESETS = ["nixie-glow", "in14", "nixie-mesh", "neon-outline", "vfd", "seg7-block-red",
                   "seg7-block-bw"]
DEFAULT_PRESETS_SMALL = ["nixie-glow", "neon-outline", "vfd", "seg7-block-red", "seg7-block-bw"]
SMALL_PARTITION = 1024 * 1024  # storage partitions below this get DEFAULT_PRESETS_SMALL
ROOT = Path(__file__).resolve().parents[1]


def storage_partition(table: Path) -> tuple[int, int]:
    """(offset, size) of the storage partition of a partition table CSV."""
    with table.open(encoding="utf-8") as f:
        for row in csv.reader(line for line in f if not line.lstrip().startswith("#")):
            cells = [c.strip() for c in row]
            if cells and cells[0] == "storage":
                return int(cells[3], 0), int(cells[4], 0)
    raise ValueError(f"{table}: no storage partition")


def default_presets(partition_size: int) -> list[str]:
    """Default faces for a storage partition of `partition_size` bytes."""
    return DEFAULT_PRESETS if partition_size >= SMALL_PARTITION else DEFAULT_PRESETS_SMALL


def render_presets(names: list[str]) -> dict[str, bytes]:
    """File name -> .etf content of facegen presets in every display size."""
    sys.path.insert(0, str(ROOT / "tools" / "facegen"))
    import facegen  # noqa: E402 (needs Pillow, only loaded when presets are asked for)

    out: dict[str, bytes] = {}
    for name in names:
        if name not in facegen.PRESETS:
            raise ValueError(f"unknown preset {name!r} (see facegen.py list)")
        for w, h in facegen.SIZES:
            out[f"{name}_{w}x{h}.etf"] = facegen.encode_face(name, (w, h))[0]
    return out


def build_image(files: list[Path], size: int, extra: dict[str, bytes] | None = None) -> bytes:
    """LittleFS image of `size` bytes with `files` and `extra` (name -> content) in /faces."""
    fs = LittleFS(block_size=BLOCK_SIZE, block_count=size // BLOCK_SIZE, name_max=255,
                  disk_version=0x00020001)
    fs.mkdir("/faces")
    content = {p.name: p.read_bytes() for p in files}
    content.update(extra or {})
    for name in sorted(content):
        with fs.open(f"/faces/{name}", "wb") as out:
            out.write(content[name])
    return bytes(fs.context.buffer)


def trim(image: bytes) -> bytes:
    """Drop erased (0xFF) blocks at the end; at least one block remains."""
    end = len(image)
    erased = bytes([0xFF]) * BLOCK_SIZE
    while end > BLOCK_SIZE and image[end - BLOCK_SIZE:end] == erased:
        end -= BLOCK_SIZE
    return image[:end]


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("table", type=Path, help="partition table CSV")
    ap.add_argument("out", type=Path, help="image file to write")
    ap.add_argument("faces", nargs="*", help=".etf files (wildcards allowed)")
    ap.add_argument("--preset", action="append", default=[],
                    help="render a facegen preset in all sizes (repeatable)")
    ap.add_argument("--trim", action="store_true",
                    help="leave out erased blocks at the end (faster to flash)")
    ap.add_argument("--default", action="store_true",
                    help=f"the initial content of a release: {', '.join(DEFAULT_PRESETS)} "
                         f"(storage below 1 MB: {', '.join(DEFAULT_PRESETS_SMALL)})")
    a = ap.parse_args(argv)
    if not a.faces and not a.preset and not a.default:
        ap.error("give .etf files, --preset or --default")
    offset, size = storage_partition(a.table)
    presets = a.preset + [p for p in (default_presets(size) if a.default else [])
                          if p not in a.preset]
    files = [Path(p) for pattern in a.faces for p in (glob.glob(pattern) or [pattern])]
    extra = render_presets(presets)
    try:
        image = build_image(files, size, extra)
    except LittleFSError as e:
        total = sum(p.stat().st_size for p in files) + sum(len(d) for d in extra.values())
        print(f"error: {e} ({total // 1024} KB of faces, partition {size // 1024} KB)",
              file=sys.stderr)
        return 1
    if a.trim:
        image = trim(image)
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_bytes(image)
    print(f"{a.out}: {len(files) + len(extra)} faces, {len(image) // 1024} KB, "
          f"flash offset 0x{offset:X}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
