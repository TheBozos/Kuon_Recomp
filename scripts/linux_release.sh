#!/usr/bin/env bash
# The Linux downloads of a version, from the last commit, made in an Ubuntu 22.04 container (linux_release.Dockerfile):
#   <out>/Kuon_Recomp-<version>-linux.tar.gz         the launcher, the code and the libraries' sources
#   <out>/Kuon_Recomp-<version>-x86_64.AppImage      the same with its compiler inside (the Steam Deck)
#   <out>/Kuon_Recomp-<version>-x86_64.AppImage-sources.tar   what the compiler's licences ask for
#   scripts/linux_release.sh <version> <out> [make_release.py options, such as --kit <a kit with deps/>]
# Run it in Linux or WSL with Docker. Then make_release.py for Windows, with the same --out, names them in the release notes.
# TOOLSET: the compiler set's folder (BozoEngine's tools/appimage/toolset.sh makes it once; its path goes into programs).
set -euo pipefail
[ $# -ge 2 ] || { echo "usage: $0 <version> <out> [make_release.py options]" >&2; exit 2; }
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
version=$1
mkdir -p "$2"
out=$(cd "$2" && pwd)
shift 2
toolset=${TOOLSET:-/var/tmp/bozo-appimage}
mkdir -p "$toolset"
commit=$(sed -n 's/.*"engine_commit": *"\([0-9a-f]*\)".*/\1/p' "$ROOT/tools/appimage.json")

mounts=()
for ((i = 1; i < $#; i++)); do
    j=$((i + 1))
    case "${!i}" in
        --kit) mounts+=(-v "${!j}:${!j}:ro") ;;
        --downloads) mkdir -p "${!j}"; mounts+=(-v "${!j}:${!j}") ;;
    esac
done
docker build -q -t kuon-linux-release - < "$ROOT/scripts/linux_release.Dockerfile"
docker run --rm --name kuon-linux-release --memory "${MEMORY:-6g}" --cpus "${CPUS:-4}" --user "$(id -u):$(id -g)" \
    -e HOME=/tmp -e GIT_CONFIG_COUNT=1 -e GIT_CONFIG_KEY_0=safe.directory -e GIT_CONFIG_VALUE_0='*' \
    -v "$ROOT:$ROOT:ro" -v "$out:$out" -v "$toolset:$toolset" "${mounts[@]}" -w "$ROOT" kuon-linux-release \
    bash -c '
set -euo pipefail
version=$1 out=$2 toolset=$3 commit=$4; shift 4
export PYTHONDONTWRITEBYTECODE=1
tar=$out/Kuon_Recomp-$version-linux.tar.gz
python3 tools/make_release.py --linux --version "$version" --out "$out" --jobs 4 "$@"
python3 tools/make_release.py --verify-zip "$tar"
engine=/tmp/engine
git init -q "$engine"
git -C "$engine" fetch -q --depth 1 https://github.com/TheBozos/BozoEngine "$commit"
git -C "$engine" checkout -q FETCH_HEAD
bash "$engine/tools/appimage/toolset.sh" "$toolset"
python3 "$engine/tools/appimage/appimage.py" --release "$tar" --toolset "$toolset" --port tools/appimage.json --out "$out" --sources
cd "$out" && sha256sum -c "Kuon_Recomp-$version-x86_64.AppImage.sha256" "Kuon_Recomp-$version-x86_64.AppImage-sources.tar.sha256"
' make "$version" "$out" "$toolset" "$commit" "$@"
