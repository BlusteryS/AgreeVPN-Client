#!/usr/bin/env bash
set -euo pipefail
platform/linux/build.sh
(
    cd build
    qmake6 ../tests/check.pro -o Makefile.check
    make -f Makefile.check -j3
    python3 ../tests/fixtures.py
    QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software ./check-client
    sudo timeout 65 sh ../tests/netns.sh
)
root=build/deb
prefix="$root/usr/lib/agreevpn"
mkdir -p "$prefix" "$root/DEBIAN" "$root/usr/bin" "$root/usr/share/applications" dist
install -m755 build/{AgreeVPN,agreevpn-helper,xray,network-version,install-network,uninstall-network} "$prefix"
install -m644 build/{network.version,agreevpn.socket,agreevpn@.service} "$prefix"
install -Dm644 assets/icon.png "$root/usr/share/icons/hicolor/64x64/apps/com.tindapp.AgreeVPN.png"
install -Dm644 assets/flags/LICENSE "$root/usr/share/doc/agreevpn/flags-license"
ln -s ../lib/agreevpn/AgreeVPN "$root/usr/bin/agreevpn"
cat > "$root/usr/share/applications/com.tindapp.AgreeVPN.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=AgreeVPN
Icon=com.tindapp.AgreeVPN
StartupWMClass=AgreeVPN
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
Depends: libqt6websockets6, libqt6svg6, qt6-qpa-plugins, qt6-wayland, qml6-module-qtquick, qml6-module-qtquick-controls, qml6-module-qtquick-layouts, qml6-module-qtquick-templates, qml6-module-qtquick-window, qml6-module-qtqml-workerscript, libsecret-tools, systemd, pkexec, libnftables1
Suggests: systemd-resolved
CONTROL
dpkg-deb --root-owner-group --build "$root" "dist/AgreeVPN-Linux-$arch.deb"
tar -C "$prefix" -czf "dist/AgreeVPN-Linux-$arch.tar.gz" .
tar -tzf "dist/AgreeVPN-Linux-$arch.tar.gz" | grep -Fx ./AgreeVPN
