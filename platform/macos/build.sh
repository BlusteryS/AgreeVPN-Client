#!/bin/bash
set -euo pipefail
arch=$(uname -m)
platform/prepare.sh "macos-$arch"
mkdir -p dist
cd build
qmake ../platform/desktop/helper.pro -o Makefile.helper CONFIG+=release "QMAKE_APPLE_DEVICE_ARCHS=$arch"
make -f Makefile.helper -j3
qmake ../AgreeVPN.pro CONFIG+=release "QMAKE_APPLE_DEVICE_ARCHS=$arch" "VERSION=${NUMERIC_VERSION:-1.0.0}"
make -j3
python3 ../tests/fixtures.py
qmake ../tests/check.pro -o Makefile.check CONFIG+=release "QMAKE_APPLE_DEVICE_ARCHS=$arch"
make -f Makefile.check -j3
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software ./check-client
bin=AgreeVPN.app/Contents/MacOS
# Qt Quick ships an optional SQL module. Its third-party drivers link
# to databases that are absent on users' machines and unused by the client.
(
    drivers=$(qmake -query QT_INSTALL_PLUGINS)/sqldrivers
    if [[ -d "$drivers" ]]; then
        mv "$drivers" ./unused-sqldrivers
        trap 'mv ./unused-sqldrivers "$drivers"' EXIT
    fi
    macdeployqt AgreeVPN.app -qmldir=../ui -executable="$bin/agreevpn-helper" 2>&1 | tee deployment.log
    if grep -q '^ERROR:' deployment.log; then exit 1; fi
)
for name in agreevpn-helper xray AgreeVPN; do
    test -x "$bin/$name"
    lipo "$bin/$name" -verify_arch "$arch"
done
# qmake can omit CFBundleVersion when the project does not ship a custom plist.
python3 - "${NUMERIC_VERSION:-1.0.0}" <<'PYTHON'
import plistlib, sys
from pathlib import Path
path = Path("AgreeVPN.app/Contents/Info.plist")
info = plistlib.loads(path.read_bytes())
info.update(CFBundleIdentifier="com.tindapp.agreevpn",
            CFBundleVersion=sys.argv[1], CFBundleShortVersionString=sys.argv[1])
path.write_bytes(plistlib.dumps(info))
PYTHON
plutil -lint AgreeVPN.app/Contents/Info.plist
codesign --force --deep --sign - AgreeVPN.app
"$bin/xray" version
"$bin/AgreeVPN" -platform offscreen &
pid=$!
sleep 4
kill -0 "$pid"
kill "$pid"
wait "$pid" || test $? = 143
../platform/macos/package.sh AgreeVPN.app "../dist/AgreeVPN-macOS-$arch.pkg"
pkgutil --payload-files "../dist/AgreeVPN-macOS-$arch.pkg" >payload.txt
grep -F 'PrivilegedHelperTools/AgreeVPN/Contents/MacOS/agreevpn-helper' payload.txt
