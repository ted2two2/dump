#!/usr/bin/env python3
"""Wrap a flat 16-bit code image in a minimal DOS MZ executable header."""

import pathlib
import struct
import sys

HEADER_SIZE = 32


def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit("usage: make_mz.py INPUT.BIN OUTPUT.EXE")
    code = pathlib.Path(sys.argv[1]).read_bytes()
    if not code:
        raise SystemExit("MZ executable code must not be empty")
    image = bytearray(HEADER_SIZE + len(code))
    pages = (len(image) + 511) // 512
    last_page = len(image) % 512
    fields = (
        0x5a4d, last_page, pages, 1, HEADER_SIZE // 16, 0x1000, 0xffff,
        0, 0xfffe, 0, 0, 0, 28, 0,
    )
    struct.pack_into("<14H", image, 0, *fields)
    struct.pack_into("<HH", image, 28, 1, 0)
    image[HEADER_SIZE:] = code
    pathlib.Path(sys.argv[2]).write_bytes(image)


if __name__ == "__main__":
    main()
