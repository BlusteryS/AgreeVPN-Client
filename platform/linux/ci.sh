#!/usr/bin/env bash
set -euo pipefail
platform/linux/build.sh
(
    cd build
    qmake6 ../tests/check.pro -o Makefile.check
    make -f Makefile.check -j3
    # Minimal GeoIP and GeoSite fixtures for documentation-only addresses.
    python3 - <<'PY'
from pathlib import Path
def field(tag, data):
    return bytes([tag, len(data)]) + data
for name, record in [('geoip', b'\x0a\x04\xc0\x00\x02\x00\x10\x18'),
                     ('geosite', b'\x08\x02' + field(18, b'example.test'))]:
    Path(name+'.dat').write_bytes(field(10, field(10,b'AGREEVPN') + field(18, record)))
PY
    QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software ./check-client
    sudo timeout 28 sh ../tests/netns.sh
)
root=build/deb
prefix="$root/usr/lib/agreevpn"
mkdir -p "$prefix" "$root/DEBIAN" "$root/usr/bin" "$root/usr/share/applications" dist
install -m755 build/{AgreeVPN,agreevpn-helper,xray,install-network,uninstall-network} "$prefix"
install -m644 build/{network.version,agreevpn.socket,agreevpn@.service} "$prefix"
install -Dm644 assets/icon.png "$root/usr/share/pixmaps/agreevpn.png"
install -Dm644 assets/flags/LICENSE "$root/usr/share/doc/agreevpn/flags-license"
ln -s ../lib/agreevpn/AgreeVPN "$root/usr/bin/agreevpn"
cat > "$root/usr/share/applications/agreevpn.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=AgreeVPN
Icon=agreevpn
Exec=agreevpn
Categories=Network;
DESKTOP
arch=$(dpkg --print-architecture)
cat > "$root/DEBIAN/control" <<CONTROL
Package: agreevpn
Architecture: $arch
Version: ${APP_VERSION:-1.0.0}
Maintainer: AgreeVPN <52814854+BlusteryS@users.noreply.github.com>
Description: AgreeVPN desktop client
Depends: libqt6websockets6, libqt6svg6, qt6-qpa-plugins, qt6-wayland, qml6-module-qtquick, qml6-module-qtquick-controls, qml6-module-qtquick-layouts, qml6-module-qtquick-templates, qml6-module-qtquick-window, qml6-module-qtqml-workerscript, libsecret-tools, systemd-resolved, pkexec
CONTROL
dpkg-deb --root-owner-group --build "$root" "dist/AgreeVPN-Linux-$arch.deb"
platform/linux/appimage.sh
