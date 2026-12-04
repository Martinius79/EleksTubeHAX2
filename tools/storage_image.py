# SPDX-License-Identifier: GPL-3.0-or-later
"""Build a LittleFS image for the `storage` partition from .etf clock faces.

    python tools/storage_image.py partitions/8MB.csv out/storage.bin out/faces/*_135x240.etf

The image has exactly the size of the partition in the given partition table; the tool prints
the flash offset. Files land in /faces. Files that do not fit are an error.
"""

from __future__ import annotations

import argparse
import csv
import glob
import sys
from pathlib import Path

from littlefs import LittleFS, LittleFSError

BLOCK_SIZE = 4096  # flash sector, fixed in joltwallet/littlefs


def storage_partition(table: Path) -> tuple[int, int]:
    """(offset, size) of the storage partition of a partition table CSV."""
    with table.open(encoding="utf-8") as f:
        for row in csv.reader(line for line in f if not line.lstrip().startswith("#")):
            cells = [c.strip() for c in row]
            if cells and cells[0] == "storage":
                return int(cells[3], 0), int(cells[4], 0)
    raise ValueError(f"{table}: no storage partition")


def build_image(files: list[Path], size: int) -> bytes:
    """LittleFS image of `size` bytes with `files` in /faces."""
    fs = LittleFS(block_size=BLOCK_SIZE, block_count=size // BLOCK_SIZE, name_max=255,
                  disk_version=0x00020001)
    fs.mkdir("/faces")
    for path in sorted(files, key=lambda p: p.name):
        with fs.open(f"/faces/{path.name}", "wb") as out:
            out.write(path.read_bytes())
    return bytes(fs.context.buffer)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("table", type=Path, help="partition table CSV")
    ap.add_argument("out", type=Path, help="image file to write")
    ap.add_argument("faces", nargs="+", help=".etf files (wildcards allowed)")
    a = ap.parse_args(argv)
    offset, size = storage_partition(a.table)
    files = [Path(p) for pattern in a.faces for p in (glob.glob(pattern) or [pattern])]
    try:
        image = build_image(files, size)
    except LittleFSError as e:
        print(f"error: {e} ({sum(p.stat().st_size for p in files) // 1024} KB of faces, "
              f"partition {size // 1024} KB)", file=sys.stderr)
        return 1
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_bytes(image)
    print(f"{a.out}: {len(files)} faces, {len(image) // 1024} KB, flash offset 0x{offset:X}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
