# NEON//X86

NEON//X86 is a small, real 32-bit x86 operating system. It boots from a BIOS floppy image, enters protected mode, draws a neon-colored VGA text interface, reads a PS/2 keyboard, and runs an interactive shell with built-in executable programs.

## Build

Requirements: GCC with 32-bit freestanding compilation support, GNU binutils, GNU Make, and Python 3.

```sh
make
```

The bootable raw disk image is `build/neon-x86.img` (1.44 MiB). Boot it in an x86 emulator such as QEMU:

```sh
qemu-system-i386 -drive file=build/neon-x86.img,format=raw,if=floppy
```

Or write the image to a floppy disk with a suitable imaging tool. **The image overwrites its target; verify the device path before writing.**

At the `neon>` prompt, enter `help` to see available shell commands. Use `ls /bin` to list bundled programs and `run <name>` to execute one.

## Scope

This is a bootable, freestanding hobby OS, not a Linux distribution. It currently uses BIOS boot, VGA text mode, polling-based PS/2 keyboard input, and an in-memory `/bin` command registry; it does not yet include a disk filesystem, multitasking, or userspace ELF loader.
