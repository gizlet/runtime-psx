#!/usr/bin/env python3
"""Generates a minimal, original, public-domain synthetic PS-X EXE for smoke testing.

The binary contains only a 2 KiB PS-X EXE header and a two-instruction MIPS R3000A
idle loop (`j 0x80010000; nop`) so PCSX ReARMed can boot it with HLE BIOS and run
through RetroArch for 120 frames without any copyrighted ROM or BIOS data.
"""

from pathlib import Path
import struct
import sys


def make_psx_exe(out_path: Path) -> None:
    hdr = bytearray(0x800)
    hdr[0:8] = b"PS-X EXE"
    # pc0 = 0x80010000, gp0 = 0, t_addr = 0x80010000, t_size = 0x800
    struct.pack_into("<IIII", hdr, 0x10, 0x80010000, 0, 0x80010000, 0x800)
    # s_addr = 0x801FFF00, s_size = 0
    struct.pack_into("<II", hdr, 0x30, 0x801FFF00, 0)
    marker = b"Gizlet synthetic PSX smoke test executable"
    hdr[0x4C:0x4C + len(marker)] = marker

    code = bytearray(0x800)
    # MIPS R3000A: j 0x80010000 (opcode 0x02, target 0x0004000) ; nop
    struct.pack_into("<II", code, 0, 0x08004000, 0x00000000)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(bytes(hdr) + bytes(code))


def main() -> None:
    if len(sys.argv) != 2:
        sys.exit(f"usage: {sys.argv[0]} OUT_DIR")
    out_dir = Path(sys.argv[1])
    make_psx_exe(out_dir / "test.exe")


if __name__ == "__main__":
    main()
