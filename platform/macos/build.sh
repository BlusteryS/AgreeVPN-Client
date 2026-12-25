#!/bin/bash
set -euo pipefail
arch=$(uname -m)
platform/prepare.sh "macos-$arch"
mkdir -p dist
cd build
qmake ../platform/desktop/helper.pro -o Makefile.helper CONFIG+=release "QMAKE_APPLE_DEVICE_ARCHS=$arch"
make -f Makefile.helper -j3
qmake ../AgreeVPN.pro CONFIG+=release "QMAKE_APPLE_DEVICE_ARCHS=$arch" VERSION=1.0.0
make -j3
bin=AgreeVPN.app/Contents/MacOS
macdeployqt AgreeVPN.app -qmldir=../ui -executable="$bin/agreevpn-helper" -no-codesign
for name in agreevpn-helper xray AgreeVPN; do
    test -x "$bin/$name"
    lipo "$bin/$name" -verify_arch "$arch"
done
codesign --force --deep --sign - AgreeVPN.app
../platform/macos/package.sh AgreeVPN.app "../dist/AgreeVPN-macOS-$arch.pkg"
pkgutil --payload-files "../dist/AgreeVPN-macOS-$arch.pkg" >payload.txt
grep -F 'PrivilegedHelperTools/AgreeVPN/Contents/MacOS/agreevpn-helper' payload.txt
