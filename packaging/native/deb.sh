#!/usr/bin/env bash
# Run as a regular user with Debian packaging tools and distribution Qt.
set -euo pipefail
test "$(id -u)" != 0
case "$1" in
  debian13) revision='1.deb13' ;;
  ubuntu2604) revision='1.ubuntu26.04' ;;
  *) exit 2 ;;
esac
version=$2
arch=$(dpkg --print-architecture)
src="NkMonitor-$version"
tar -xJf "$src-source.tar.xz"
bash "$src/packaging/native/check.sh" "$src" build-test
cmake -S "$src" -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/usr -DQT_QML_NO_CACHEGEN=ON -DBUILD_TESTING=OFF -DCMAKE_SKIP_INSTALL_RPATH=ON
cmake --build build-release --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
DESTDIR="$PWD/stage" cmake --install build-release --strip
mkdir -p debian stage/DEBIAN
cat > debian/control <<'EOF'
Source: nkmonitor
Section: utils
Priority: optional
Maintainer: NextKde <noreply@github.com>

Package: nkmonitor
Architecture: any
Description: Monitor local Linux processes and resource use
EOF
shlibs=$(dpkg-shlibdeps -O -estage/usr/bin/nkmonitor)
test -n "${shlibs#shlibs:Depends=}"
[[ "$shlibs" == shlibs:Depends=* ]]
qml='qt6-qpa-plugins, qt6-wayland, libqt6svg6, qt6-svg-plugins, qml6-module-qtcore, qml6-module-qtqml, qml6-module-qtqml-models, qml6-module-qtqml-workerscript, qml6-module-qtquick, qml6-module-qtquick-controls, qml6-module-qtquick-dialogs, qml6-module-qtquick-effects, qml6-module-qtquick-layouts, qml6-module-qtquick-shapes, qml6-module-qtquick-templates, qml6-module-qtquick-window, qml6-module-qt5compat-graphicaleffects, qml6-module-qt-labs-folderlistmodel'
cat > stage/DEBIAN/control <<EOF
Package: nkmonitor
Version: $version-$revision
Architecture: $arch
Maintainer: NextKde <noreply@github.com>
Section: utils
Priority: optional
Homepage: https://github.com/NextKde/NkMonitor
Installed-Size: $(du -sk stage/usr | cut -f1)
Depends: ${shlibs#shlibs:Depends=}, $qml
Description: Native Linux activity monitor
 Inspect process, memory, disk and network activity using a Qt Quick interface.
EOF
dpkg-deb --root-owner-group --build stage "nkmonitor_${version}-${revision}_${arch}.deb"
