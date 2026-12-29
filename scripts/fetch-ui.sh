#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
dest=third_party/nextkdeAppDemo
pin=$(cat KOS_UI_REVISION)
if test -f "$dest/SNAPSHOT_REVISION" && test "$(cat "$dest/SNAPSHOT_REVISION")" = "$pin"; then
    echo "Bundled Kos.Ui snapshot $pin"
    exit 0
fi
if ! test -e "$dest/.git"; then
    git submodule update --init --depth=1 -- "$dest"
fi
if ! test "$(git -C "$dest" rev-parse HEAD)" = "$pin" || test -n "$(git -C "$dest" status --porcelain)"; then
    echo "Expected clean Kos.Ui submodule at $pin. Existing changes have been left intact." >&2
    exit 1
fi
echo "Kos.Ui $pin"
