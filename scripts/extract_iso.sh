#!/usr/bin/env bash
# Usage: scripts/extract_iso.sh <path-to-Kuon-USA.iso>
# Extracts what the build needs into game/: SYSTEM.CNF, the executable and the IOP modules. The rest stays in the image
# (ALL.BND and the movies are read from it; DUMMY2.OUT is 512 MiB of zeros).
source "$(dirname "$0")/common.sh"
ISO="${1:-}"
command -v bsdtar > /dev/null || { echo "bsdtar is missing (Debian, Ubuntu: apt install libarchive-tools; Fedora: bsdtar)"; exit 1; }
[ -f "$ISO" ] || { echo "usage: $0 <iso>"; exit 1; }
mkdir -p "$GAME_DIR"
bsdtar -xf "$ISO" -C "$GAME_DIR" SYSTEM.CNF SLUS_210.07 IOP
chmod -R u+w "$GAME_DIR"
[ -f "$ELF" ] || { echo "ELF not found after extraction: $ELF (is this the NTSC-U SLUS-21007 disc?)"; exit 1; }
echo "Extracted to $GAME_DIR"
# The port is built against this disc's executable only.
want=daaee74780e8294dd27f06c8649a1d08a141734b
have=$(sha1sum "$ELF" | cut -d' ' -f1)
[ "$have" = "$want" ] || { echo "$ELF: SHA-1 is $have, expected $want (another disc version?)"; exit 1; }
