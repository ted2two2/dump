#!/usr/bin/env python3
"""Embed flat executable images and a welcome file in the kernel."""

import pathlib
import sys


def array(name: str, data: bytes) -> str:
    values = ", ".join(f"0x{byte:02x}" for byte in data)
    return f"static const unsigned char {name}[] = {{{values}}};\n"


def main() -> None:
    if len(sys.argv) != 4:
        raise SystemExit("usage: embed_ramfs.py HELLO.BIN NEOFETCH.BIN OUTPUT.H")
    hello_path, neofetch_path, output_path = map(pathlib.Path, sys.argv[1:])
    hello = hello_path.read_bytes()
    neofetch = neofetch_path.read_bytes()
    if not hello or not neofetch:
        raise SystemExit("embedded executable images must not be empty")
    content = "#ifndef NEON_RAMFS_IMAGES_H\n#define NEON_RAMFS_IMAGES_H\n"
    content += array("ramfs_hello", hello)
    content += array("ramfs_neofetch", neofetch)
    content += 'static const char ramfs_readme[] = "NEON//X86 RAMFS\\nFlat x86 programs use int 0x80 syscalls.\\n";\n'
    content += "#endif\n"
    output_path.write_text(content, encoding="ascii")


if __name__ == "__main__":
    main()
