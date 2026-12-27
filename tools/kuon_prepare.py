"""kuon_prepare.py <SLUS_210.07> <out.elf>: the executable as bozo-recomp should read it.

SLUS_210.07 is stripped down to one executable section, 0x100000-0x257e80, that holds the EE code, then the VU1
microprograms (22 VIF MPG packets, 0x21c900-0x2249a0) and all the data. bozo-recomp translates what a code section covers,
so that section is cut at the end of the code. The program header (the load image) is unchanged, and the runner loads this
file. docs/RECOMP_NOTES.md has the evidence.
"""
import hashlib
import struct
import sys
from pathlib import Path

ELF_SHA1 = 'daaee74780e8294dd27f06c8649a1d08a141734b'  # SLUS_210.07, NTSC-U 1.02
SECTION = 4
SECTION_START, SECTION_SIZE = 0x100000, 0x157E80
CODE_END = 0x21C900  # after the last function (0x21c7f8, jr ra at 0x21c8e4); a DMA tag and VIF codes follow


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    elf = bytearray(Path(sys.argv[1]).read_bytes())
    if hashlib.sha1(elf).hexdigest() != ELF_SHA1:
        print('SLUS_210.07: not the NTSC-U Kuon executable this port is built against', file=sys.stderr)
        return 1
    header = struct.unpack_from('<I', elf, 0x20)[0] + SECTION * 40
    if struct.unpack_from('<I', elf, header + 12)[0] != SECTION_START or \
            struct.unpack_from('<I', elf, header + 20)[0] != SECTION_SIZE:
        print('SLUS_210.07: unexpected section table', file=sys.stderr)
        return 1
    struct.pack_into('<I', elf, header + 20, CODE_END - SECTION_START)
    Path(sys.argv[2]).write_bytes(elf)
    return 0


if __name__ == '__main__':
    sys.exit(main())
