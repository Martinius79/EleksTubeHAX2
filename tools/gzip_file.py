#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Gzip a file reproducibly (no time stamp or name in the header): gzip_file.py IN OUT"""

from __future__ import annotations

import gzip
import sys
from pathlib import Path


def main() -> int:
    src, dst = Path(sys.argv[1]), Path(sys.argv[2])
    data = gzip.compress(src.read_bytes(), compresslevel=9, mtime=0)
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(data)
    return 0


if __name__ == "__main__":
    sys.exit(main())
