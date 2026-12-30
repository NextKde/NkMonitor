#!/usr/bin/env bash
# Test-only. Build the Settings adapter separately, then deploy the same
# NkMonitor archive on a clean runtime without an application compiler.
set -euo pipefail
[[ -f /.dockerenv && "$EUID" == 0 && "$#" == 6 ]]
mode=$1
family=$2
arch=$3
version=$4
revision=$5
manifest_sha=$6
[[ "$arch" == "$(uname -m)" && "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]
[[ "$revision" =~ ^[a-f0-9]{40}$ && "$manifest_sha" =~ ^[a-f0-9]{64}$ ]]
source /etc/os-release
case "$family" in
    debian13) [[ "$ID" == debian && "$VERSION_ID" == 13 ]] ;;
    ubuntu2604) [[ "$ID" == ubuntu && "$VERSION_ID" == 26.04 ]] ;;
    *) exit 2 ;;
esac
export LANG=C.UTF-8 DEBIAN_FRONTEND=noninteractive
apt-get -o Acquire::Retries=3 update
packages=(python3 util-linux passwd)
case "$mode" in
    adapter)
        packages+=(build-essential cmake ninja-build qt6-base-dev qt6-declarative-dev
            qt6-declarative-dev-tools libarchive-dev)
        ;;
    runtime)
        packages+=(gnupg gpgv weston wayland-utils dbus-daemon fonts-dejavu-core
            libqt6svg6 qt6-svg-plugins qt6-wayland qt6-qpa-plugins qml6-module-qtcore qml6-module-qtqml
            qml6-module-qtqml-models qml6-module-qtqml-workerscript qml6-module-qtquick
            qml6-module-qtquick-controls qml6-module-qtquick-dialogs qml6-module-qtquick-effects
            qml6-module-qtquick-layouts qml6-module-qtquick-shapes qml6-module-qtquick-templates
            qml6-module-qtquick-window qml6-module-qt5compat-graphicaleffects
            qml6-module-qt-labs-folderlistmodel)
        ;;
    *) exit 2 ;;
esac
apt-get -o Acquire::Retries=3 install -y --no-install-recommends "${packages[@]}"
useradd --create-home tester
cd /home/tester
tests=/settings/apps/settings/tests/store/native
if [[ "$mode" == adapter ]]; then
    runuser -u tester -- cmake -S "$tests" -B build -GNinja -DCMAKE_BUILD_TYPE=Release \
        -DQT_QML_NO_CACHEGEN=ON -DCMAKE_SKIP_RPATH=ON
    runuser -u tester -- cmake --build build --parallel 3 --target kos-apps fixture-cli payload
    install -m755 build/kos-apps build/fixture-cli build/payload /adapter/
    exit 0
fi

test ! -e /usr/bin/nkmonitor
if command -v c++ || command -v cmake; then
    echo "The market runtime must not depend on a local compiler" >&2
    exit 1
fi
runuser -u tester -- python3 -B /ci/market.py check "$version" "$revision" /package \
    --arch "$arch" --manifest-sha "$manifest_sha"
runuser -u tester -- dbus-run-session -- bash -euo pipefail -s -- "$tests" "$version" "$revision" <<'RUN'
cd "$HOME"
export XDG_RUNTIME_DIR="$HOME/session" XDG_SESSION_TYPE=wayland
export QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Basic
install -d -m 0700 "$XDG_RUNTIME_DIR"
weston --no-config --backend=headless --width=1600 --height=1040 --renderer=pixman \
    --socket=wayland-test --idle-time=0 >weston.log 2>&1 &
pid=$!
trap 'kill "$pid" 2>/dev/null || true; wait "$pid" || true' EXIT
export WAYLAND_DISPLAY="$XDG_RUNTIME_DIR/wayland-test"
for i in {1..100}; do
    if [[ -S "$WAYLAND_DISPLAY" ]] && wayland-info >interfaces.txt; then break; fi
    if ! kill -0 "$pid"; then cat weston.log; exit 1; fi
    sleep 0.1
done
grep -q xdg_wm_base interfaces.txt
python3 -Bu /ci/market_scenario.py "$1" /adapter /package "$2" "$3" --wayland
RUN
test ! -e /usr/bin/nkmonitor
echo "PASS native-bundle and Weston on $family $arch, manifest $manifest_sha"
