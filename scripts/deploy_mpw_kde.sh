#!/usr/bin/env bash
# Promote a tested native Release build to the current numbered KDE entry.
set -euo pipefail
build=$(realpath "${1:?Specify the CMake build directory}")
src=$(cd -- "$(dirname -- "$0")/.." && pwd)
revision=$(git -C "$src" rev-parse --short=12 HEAD)
grep -Fxq "CMAKE_HOME_DIRECTORY:INTERNAL=$src" "$build/CMakeCache.txt"
base="$HOME/.local/opt/orca-mpw"
entry="${XDG_DATA_HOME:-$HOME/.local/share}/applications/orca-mpw-04.desktop"
test -x "$build/src/orca-slicer"
test -x "$build/tests/slic3rutils/slic3rutils_tests"
"$build/tests/slic3rutils/slic3rutils_tests" '[printer_agent][plate],[PlatePrinterProfile]'
test -f "$entry"
stage=$(mktemp -d "$base/.upstream.XXXXXXXX")
desktop=$(mktemp --suffix=.desktop "$(dirname "$entry")/.orca-mpw.XXXXXXXX")
trap 'rm -rf -- "$stage"; rm -f -- "$desktop"' EXIT
mkdir "$stage/bin"
cp --reflink=auto "$build/src/orca-slicer" "$stage/bin/"
cp -aL --reflink=auto "$build/resources" "$stage/resources"
for part in "$build"/src/lib*.so* "$build/src/python" "$build/src/tools"; do
    if [[ -e "$part" ]]; then cp -aL --reflink=auto "$part" "$stage/bin/"; fi
done
install -m755 "$src/scripts/mpw-diagnostics" "$stage/mpw-diagnostics"
printf '%s\n' "$revision" > "$stage/BUILD.txt"
cat > "$stage/launch" <<'LAUNCH'
#!/bin/sh
base=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if [ "$#" = 1 ] && [ "$1" = --mpw-report ]; then
    exec "$base/mpw-diagnostics" --mpw-report
fi
exec "$base/mpw-diagnostics" "$(cat "$base/BUILD.txt")" /usr/bin/env "$base/bin/orca-slicer" "$@"
LAUNCH
chmod 755 "$stage/launch"
"$stage/launch" --help >/dev/null
release="$base/04-upstream-$revision"
cp "$entry" "$desktop"
desktop-file-edit --set-name="Orca MPW #04 — Upstream + Diagnostics" \
    --set-key=Exec --set-value="\"$release/launch\" %u" "$desktop"
desktop-file-validate "$desktop"
if [[ ! -d "$release" ]]; then mv -T -- "$stage" "$release"; fi
"$release/launch" --help >/dev/null
chmod 644 "$desktop"
mv -fT -- "$desktop" "$entry"
kbuildsycoca6
printf 'Installed %s\n' "$release"
