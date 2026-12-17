# NEON//X86

NEON//X86 is a small, real 32-bit x86 operating system. It boots from a BIOS floppy image, enters protected mode, draws a neon-colored VGA text interface, reads a PS/2 keyboard, and runs an interactive shell with built-in executable programs.

## Build

Requirements: GCC with 32-bit freestanding compilation support, GNU binutils, GNU Make, and Python 3.

```sh
make
make test-mz
```

The bootable raw disk image is `build/neon-x86.img` (1.44 MiB). Boot it in an x86 emulator such as QEMU:

```sh
qemu-system-i386 -drive file=build/neon-x86.img,format=raw,if=floppy
```

Or write the image to a floppy disk with a suitable imaging tool. **The image overwrites its target; verify the device path before writing.**

At the `neon>` prompt, enter `help` to see available shell commands. `ls /bin` lists programs; `run hello` loads a flat binary and `run hello.exe` starts a 16-bit MZ executable in the DOS compatibility interpreter. `write /tmp/note hello neon` creates a volatile file, `cat /tmp/note` reads it, and `rm /tmp/note` removes it. `colors` displays all VGA text colors, and `color cyan` changes the prompt.

## Scope

The kernel includes a fixed-capacity RAM filesystem (16 files, up to 2048 bytes each), a flat-binary loader, and `int 0x80` syscalls: `write` (1: EBX buffer, ECX length, EDX VGA color), `exit` (0: EBX status), `calls` (2: EAX syscall count), and `clear` (3). Flat programs are assembled to raw i386 bytes and bundled into the initial RAMFS at build time.

MZ support validates DOS EXE headers, loads the image and applies relocation entries in a 1 MiB emulated real-mode address space, then interprets a bounded 8086/80186 instruction subset. Supported groups include arithmetic and logic, multiply/divide, shifts/rotates, conditional branches and loops, stack/segment operations, string instructions with `REP`, and control/flag instructions (`CLI`, `STI`, `HLT`, `CLC`, `STC`, `CLD`, `STD`, `PUSHF`, `POPF`). `HLT` ends the emulated program; `CLI`/`STI` update virtual flags but do not mask or enable host interrupts. DOS `INT 20h`, `INT 21h/AH=02h`, `09h`, `30h`, and `4Ch`, plus BIOS teletype `INT 10h/AH=0Eh`, are supported. Port I/O is isolated and returns zero/ignores writes. The bundled `hello.exe` exercises the MZ relocation table and DOS string-output/exit services. This is intended for small DOS programs; it is not a complete PC emulator and does not run arbitrary commercial DOS software.

This is a bootable, freestanding hobby OS, not a Linux distribution. BIOS boot, VGA text mode, and polling-based PS/2 input are supported. Flat binaries and syscalls currently execute at kernel privilege with a shared address space; the MZ interpreter is isolated from kernel execution but has no DOS disk or keyboard services. The system does not provide multitasking, persistence, or a disk filesystem.
