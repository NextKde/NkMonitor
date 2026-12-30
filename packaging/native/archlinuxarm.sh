#!/usr/bin/env bash
# Docker's official Arch image is x86_64 only. Use the official Arch Linux ARM
# generic root filesystem directly on a native, disposable ARM64 runner.
set -euo pipefail
[[ "$GITHUB_ACTIONS" == true && "$(uname -m)" == aarch64 && "$RUNNER_ARCH" == ARM64 ]]
# This exact digest was checked against the 2026-08-05 upstream detached
# signature and the fingerprint published at https://archlinuxarm.org/about/downloads
# 68B3537F39A313B3E574D06777193F152BDBE6A6. Reverify before changing the pin.
sha=42a4eeaa038994ffd31fa173256ef2f0ef511358eeb41b9ea1f8626391b9b319
image=nkmonitor-archlinuxarm:20260805
rootfs="$RUNNER_TEMP/archlinuxarm-system.tar.gz"
curl --fail --location --proto '=https' --proto-redir '=https' --show-error --silent \
  --connect-timeout 15 --max-time 300 --retry 2 --max-filesize 829367415 \
  https://mi.us.mirror.archlinuxarm.org/os/ArchLinuxARM-aarch64-latest.tar.gz -o "$rootfs"
echo "$sha  $rootfs" | sha256sum -c -
docker image import --platform=linux/arm64 "$rootfs" "$image"
test "$(docker image inspect --format '{{.Architecture}}' "$image")" = arm64
