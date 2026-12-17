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

At the `neon>` prompt, enter `help` to see available shell commands. `ls /bin` lists flat binaries; `run hello` loads one into RAM and executes it. `write /tmp/note hello neon` creates a volatile file, `cat /tmp/note` reads it, and `rm /tmp/note` removes it. `colors` displays all VGA text colors, and `color cyan` changes the prompt.

## Scope

The kernel includes a fixed-capacity RAM filesystem (16 files, up to 2048 bytes each), a flat-binary loader, and `int 0x80` syscalls: `write` (1: EBX buffer, ECX length, EDX VGA color), `exit` (0: EBX status), `calls` (2: EAX syscall count), and `clear` (3). Flat programs are assembled to raw i386 bytes and bundled into the initial RAMFS at build time.

This is a bootable, freestanding hobby OS, not a Linux distribution. BIOS boot, VGA text mode, and polling-based PS/2 input are supported. Programs and syscalls currently execute at kernel privilege with a shared address space; this is not a security boundary and does not provide multitasking, persistence, or a disk filesystem.
