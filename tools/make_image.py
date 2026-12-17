#!/usr/bin/env python3
"""Create a BIOS-bootable 1.44 MiB floppy image."""

import pathlib
import sys

FLOPPY_SIZE = 1_474_560
SECTOR_SIZE = 512
KERNEL_SECTORS = 128


def main() -> None:
    if len(sys.argv) != 4:
        raise SystemExit("usage: make_image.py BOOT.BIN KERNEL.BIN OUTPUT.IMG")
    boot_path, kernel_path, image_path = map(pathlib.Path, sys.argv[1:])
    boot = boot_path.read_bytes()
    kernel = kernel_path.read_bytes()
    if len(boot) != SECTOR_SIZE or boot[510:512] != b"\x55\xaa":
        raise SystemExit("boot sector must be 512 bytes and end in the BIOS boot signature")
    if not kernel or len(kernel) > KERNEL_SECTORS * SECTOR_SIZE:
        raise SystemExit(f"kernel must fit in {KERNEL_SECTORS * SECTOR_SIZE} bytes")
    image = bytearray(FLOPPY_SIZE)
    image[:SECTOR_SIZE] = boot
    image[SECTOR_SIZE:SECTOR_SIZE + len(kernel)] = kernel
    image_path.write_bytes(image)


if __name__ == "__main__":
    main()
