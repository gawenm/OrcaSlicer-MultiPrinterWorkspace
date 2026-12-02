#!/usr/bin/env bash
# Add diagnostics to a numbered native installation with an existing KDE launcher.
set -eu
base=$(realpath -- "${1:?Pass the numbered Orca MPW installation directory}")
test -x "$base/bin/orca-slicer"
test -x "$base/launch"
tools_dir=$(cd -- "$(dirname -- "$0")" && pwd)
install -m755 "$tools_dir/mpw-diagnostics" "$base/mpw-diagnostics"
if grep -Fq 'exec "$base/mpw-diagnostics"' "$base/launch"; then exit 0; fi
if [[ -e "$base/launch.original" ]]; then echo "Existing launcher backup found; stopping." >&2; exit 1; fi
cp -p -- "$base/launch" "$base/launch.original"
stage=$(mktemp "$base/.launch.XXXXXXXX")
trap 'rm -f -- "$stage"' EXIT
cat > "$stage" <<'LAUNCH'
#!/bin/sh
base=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if [ "$#" -eq 1 ] && [ "$1" = "--mpw-report" ]; then
    exec "$base/mpw-diagnostics" --mpw-report
fi
exec "$base/mpw-diagnostics" "${base##*/}" /usr/bin/env "$base/launch.original" "$@"
LAUNCH
chmod 755 "$stage"
mv -f -- "$stage" "$base/launch"
