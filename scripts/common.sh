# Sourced by the other scripts. Resolves the repo root and tool paths.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export PATH="/c/msys64/ucrt64/bin:$HOME/.local/share/mise/shims:$PATH"

GAME_DIR="$ROOT/game"
ELF="$GAME_DIR/SLUS_210.07"
GAME_BUILD="${GAME_BUILD:-$ROOT/build/bozo}"
# At most 8 by default: every job holds memory, and the rest of the PC needs some.
JOBS="${JOBS:-$(( $(nproc) < 8 ? $(nproc) : 8 ))}"

# Native executables carry .exe on Windows (MSYS2).
EXE=""
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) EXE=".exe" ;; esac

# GCC needs a temporary folder; a shell started without TMP/TEMP sends it to C:\Windows (refused).
if [ -z "${TMP:-}" ] || [ -z "${TEMP:-}" ]; then
    mkdir -p "$ROOT/build/tmp"
    export TMP="$ROOT/build/tmp" TEMP="$ROOT/build/tmp"
fi
