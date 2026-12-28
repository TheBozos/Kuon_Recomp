#!/usr/bin/env bash
# Rebuilds recomp/kuon_symbols.txt (SLUS_210.07 has no symbols) with BozoEngine's matcher, from reference executables
# that keep theirs and the names read by hand in recomp/kuon_symbols_reviewed.txt. Report: build/bozo/kuon_symbols_report.txt
# Usage: scripts/symbols.sh <reference.elf>...   (the player's own discs, never committed. In this order the map used
#        Amplitude's and The Lord of the Rings: The Third Age's, both named by tools/symref.py from their ports' maps, then
#        SLUS_205.15, SLUS_203.09, SLUS_213.44, SCUS_971.11, SCUS_971.01 and SLUS_200.18 as they are)
source "$(dirname "$0")/common.sh"
[ $# -gt 0 ] || { echo "usage: $0 <reference.elf>..."; exit 1; }
mkdir -p "$ROOT/build/bozo"
refs=()
for ref in "$@"; do refs+=(--ref "$ref"); done
python -I "$ROOT/BozoEngine/tools/symbolmap/bozo_symbolmap.py" engine-names "$ROOT/BozoEngine" "$ROOT/build/bozo/want.txt"
python -I "$ROOT/BozoEngine/tools/symbolmap/bozo_symbolmap.py" match "$ELF" "${refs[@]}" \
    --reviewed "$ROOT/recomp/kuon_symbols_reviewed.txt" --want "$ROOT/build/bozo/want.txt" \
    --out "$ROOT/recomp/kuon_symbols.txt" --report "$ROOT/build/bozo/kuon_symbols_report.txt"
head -2 "$ROOT/build/bozo/kuon_symbols_report.txt"
