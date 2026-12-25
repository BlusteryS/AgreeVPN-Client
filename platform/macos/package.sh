#!/bin/sh
set -eu
# Package the signed app and a separate, system-owned copy of its network tools.
app=${1:?Path to signed AgreeVPN.app}
destination=${2:?Output pkg path}
scripts=$(dirname "$0")
/usr/bin/codesign --verify --deep --strict "$app"
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
helper="$stage/root/Library/PrivilegedHelperTools/AgreeVPN/Contents"
mkdir -p "$stage/scripts" "$stage/root/Applications" "$helper/MacOS"
/usr/bin/ditto "$app" "$stage/root/Applications/AgreeVPN.app"
/usr/bin/ditto "$app/Contents/Frameworks" "$helper/Frameworks"
for name in agreevpn-helper xray; do
    /usr/bin/ditto "$app/Contents/MacOS/$name" "$helper/MacOS/$name"
done
cp "$scripts"/postinstall "$scripts"/com.tindapp.agreevpn.plist "$stage/scripts/"
set --
if [ -n "${INSTALLER_IDENTITY:-}" ]; then set -- --sign "$INSTALLER_IDENTITY"; fi
/usr/bin/pkgbuild "$@" --root "$stage/root" --scripts "$stage/scripts" --ownership recommended \
    --identifier com.tindapp.agreevpn --version "$(/usr/bin/plutil -extract CFBundleVersion raw "$app/Contents/Info.plist")" \
    "$destination"
