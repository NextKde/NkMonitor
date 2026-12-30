#!/usr/bin/env bash
# Disposable build and clean install containers. Never run on a user's desktop.
set -euo pipefail
[[ -f /.dockerenv && "${NKM_CONTAINER:-}" == 1 && "$EUID" == 0 ]]
mode=$1
family=$2
arch=$3
version=$4
[[ "$arch" == "$(uname -m)" && "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]
[[ "$mode" == build || "$mode" == test ]]
export LANG=C.UTF-8 DEBIAN_FRONTEND=noninteractive
case "$family" in
  debian13|ubuntu2604)
    apt-get -o Acquire::Retries=3 update
    packages=(ca-certificates python3 passwd util-linux fonts-dejavu-core desktop-file-utils appstream)
    if [[ "$mode" == build ]]; then
      packages+=(build-essential cmake ninja-build qt6-base-dev qt6-declarative-dev libqt6svg6 qt6-svg-plugins
        qml6-module-qtcore qml6-module-qtqml qml6-module-qtqml-models qml6-module-qtqml-workerscript
        qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-dialogs
        qml6-module-qtquick-effects qml6-module-qtquick-layouts qml6-module-qtquick-shapes
        qml6-module-qtquick-templates qml6-module-qtquick-window qml6-module-qt5compat-graphicaleffects
        qml6-module-qt-labs-folderlistmodel xz-utils)
    fi
    apt-get -o Acquire::Retries=3 install -y --no-install-recommends "${packages[@]}"
    ;;
  arch)
    if [[ "$arch" == aarch64 ]]; then
      grep -Eq '^NoNewPrivs:[[:space:]]+1$' /proc/self/status
      # Standard distro package trust in this disposable container only.
      grep -Eq '^SigLevel[[:space:]]*=[[:space:]]*Required DatabaseOptional' /etc/pacman.conf
      printf '%s\n' "Server = https://mi.us.mirror.archlinuxarm.org/\$arch/\$repo" > /etc/pacman.d/mirrorlist
      pacman-key --init
      pacman-key --populate archlinuxarm
    fi
    packages=(python shadow util-linux ttf-dejavu desktop-file-utils appstream)
    if [[ "$mode" == build ]]; then
      packages+=(base-devel libgcc libstdc++ cmake ninja qt6-base qt6-declarative qt6-svg qt6-5compat)
    fi
    pacman -Syu --noconfirm --needed "${packages[@]}"
    ;;
  fedora44)
    packages=(python3 shadow-utils util-linux dejavu-sans-fonts desktop-file-utils appstream rpm)
    if [[ "$mode" == build ]]; then
      packages+=(gcc-c++ cmake ninja-build qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtsvg
                 qt6-qt5compat rpm-build redhat-rpm-config xz tar)
    fi
    dnf -y install --setopt=install_weak_deps=False "${packages[@]}"
    ;;
  *) exit 2 ;;
esac
useradd --create-home --shell /bin/bash tester
cd /home/tester
if [[ "$mode" == build ]]; then
  cp "/inputs/NkMonitor-$version-source.tar.xz" /inputs/PKGBUILD .
  export CMAKE_BUILD_PARALLEL_LEVEL=2
  SOURCE_DATE_EPOCH="$(python3 -c 'import json; print(json.load(open("/inputs/source.json"))["epoch"])')"
  export SOURCE_DATE_EPOCH
  # The historic bridge has a separate opt-in test. Only native binaries ship.
  if [[ "$family" == debian13 ]]; then export NKMONITOR_READER_TESTS=ON; fi
  case "$family" in
    arch)
      runuser -u tester -- makepkg --cleanbuild --check --noconfirm
      cp -- nkmonitor-*.pkg.tar.* /outputs/
      ;;
    debian13|ubuntu2604)
      runuser -u tester -- bash /ci/deb.sh "$family" "$version"
      cp -- nkmonitor_*.deb /outputs/
      ;;
    fedora44)
      install -d -o tester -g tester rpmbuild rpmbuild/SOURCES rpmbuild/SPECS
      cp "NkMonitor-$version-source.tar.xz" rpmbuild/SOURCES/
      sed "s/@VERSION@/$version/g" /ci/nkmonitor.spec.in > rpmbuild/SPECS/nkmonitor.spec
      runuser -u tester -- rpmbuild --define '_smp_mflags -j2' -bb rpmbuild/SPECS/nkmonitor.spec
      cp -- rpmbuild/RPMS/"$arch"/nkmonitor-[0-9]*.rpm /outputs/
      ;;
  esac
  test "$(find /outputs -type f | wc -l)" = 1
  cd /outputs
  sha256sum nkmonitor* > SHA256SUMS
  exit 0
fi

cd /inputs
sha256sum -c SHA256SUMS
test ! -e /usr/bin/nkmonitor
case "$family" in
  arch)
    pacman -U --noconfirm ./nkmonitor-*.pkg.tar.*
    pacman -Q nkmonitor
    ;;
  debian13|ubuntu2604)
    apt-get -o Acquire::Retries=3 install -y --no-install-recommends ./nkmonitor_*.deb
    dpkg-query -W nkmonitor
    ;;
  fedora44)
    dnf -y install --setopt=install_weak_deps=False ./nkmonitor-*.rpm
    rpm -q nkmonitor
    ;;
esac
cd /home/tester
# The package dependencies must provide both desktop QPA backends.
find /usr/lib* -path '*/qt6/plugins/platforms/libqwayland*.so' -print | grep -E '.+\.so$'
find /usr/lib* -path '*/qt6/plugins/platforms/libqxcb.so' -print | grep -E '.+\.so$'
desktop-file-validate /usr/share/applications/org.nextkde.NkMonitor.desktop
appstreamcli validate --no-net /usr/share/metainfo/org.nextkde.NkMonitor.metainfo.xml
runuser -u tester -- python3 /ci/smoke.py "$version"
runuser -u tester -- touch /home/tester/user-fixture
case "$family" in
  arch) pacman -R --noconfirm nkmonitor ;;
  debian13|ubuntu2604) apt-get remove -y nkmonitor ;;
  fedora44) rpm -e nkmonitor ;;
esac
test ! -e /usr/bin/nkmonitor
test ! -e /usr/share/applications/org.nextkde.NkMonitor.desktop
test ! -e /usr/share/metainfo/org.nextkde.NkMonitor.metainfo.xml
test ! -e /usr/share/licenses/nkmonitor/Kos.Ui-LICENSE
test ! -e /usr/share/licenses/nkmonitor/provenance.json
test ! -e /usr/share/icons/hicolor/scalable/apps/org.nextkde.NkMonitor.svg
test -f /home/tester/user-fixture
echo "PASS native package install, clean startup and uninstall on $family $arch"
