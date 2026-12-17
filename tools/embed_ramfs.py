#!/usr/bin/env python3
"""Embed flat and DOS MZ executable images in the kernel."""

import pathlib
import sys


def array(name: str, data: bytes) -> str:
    values = ", ".join(f"0x{byte:02x}" for byte in data)
    return f"static const unsigned char {name}[] = {{{values}}};\n"


def main() -> None:
    if len(sys.argv) != 5:
        raise SystemExit("usage: embed_ramfs.py HELLO.BIN NEOFETCH.BIN HELLO.EXE OUTPUT.H")
    hello_path, neofetch_path, mzhello_path, output_path = map(pathlib.Path, sys.argv[1:])
    hello = hello_path.read_bytes()
    neofetch = neofetch_path.read_bytes()
    mzhello = mzhello_path.read_bytes()
    if not hello or not neofetch or not mzhello:
        raise SystemExit("embedded executable images must not be empty")
    if mzhello[:2] != b"MZ":
        raise SystemExit("DOS executable image is missing its MZ signature")
    content = "#ifndef NEON_RAMFS_IMAGES_H\n#define NEON_RAMFS_IMAGES_H\n"
    content += array("ramfs_hello", hello)
    content += array("ramfs_neofetch", neofetch)
    content += array("ramfs_mzhello", mzhello)
    content += 'static const char ramfs_readme[] = "NEON//X86 RAMFS\\nFlat x86 programs use int 0x80 syscalls.\\n";\n'
    content += "#endif\n"
    output_path.write_text(content, encoding="ascii")


if __name__ == "__main__":
    main()
