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
mkdir -p "$stage/scripts" "$helper/MacOS"
# The privileged helper has no UI. Copy only its actual Qt dependencies.
mkdir -p "$helper/Frameworks"
copy_frameworks() {
    otool -L "$1" | awk '/@.*\.framework\// {print $1}' | while read -r dep; do
        framework=$(printf '%s' "$dep" | sed -E 's|^.*[/]([^/]+\.framework)/.*$|\1|')
        [ -d "$helper/Frameworks/$framework" ] && continue
        /usr/bin/ditto "$app/Contents/Frameworks/$framework" "$helper/Frameworks/$framework"
        copy_frameworks "$helper/Frameworks/$framework/${framework%.framework}"
    done
}
copy_frameworks "$app/Contents/MacOS/agreevpn-helper"
test -d "$helper/Frameworks/QtCore.framework"
for name in agreevpn-helper xray; do
    /usr/bin/ditto "$app/Contents/MacOS/$name" "$helper/MacOS/$name"
done
# Argument-free execution without a launchd socket must hit the UID guard.
if lipo "$helper/MacOS/agreevpn-helper" -verify_arch "$(uname -m)"; then
    status=0
    "$helper/MacOS/agreevpn-helper" || status=$?
    test "$status" = 1
fi
cp "$scripts"/postinstall "$scripts"/com.tindapp.agreevpn.plist "$stage/scripts/"
set --
if [ -n "${INSTALLER_IDENTITY:-}" ]; then set -- --sign "$INSTALLER_IDENTITY"; fi
version=$(/usr/bin/plutil -extract CFBundleVersion raw "$app/Contents/Info.plist")
printf '%s\n' "$version" > "$helper/network.version"
/usr/bin/pkgbuild "$@" --root "$stage/root" --scripts "$stage/scripts" --ownership recommended \
    --identifier com.tindapp.agreevpn.network --version "$version" "$stage/Network.pkg"
mkdir -p "$stage/root/Applications"
/usr/bin/ditto "$app" "$stage/root/Applications/AgreeVPN.app"
/usr/bin/pkgbuild "$@" --root "$stage/root" --scripts "$stage/scripts" --ownership recommended \
    --identifier com.tindapp.agreevpn --version "$version" \
    "$destination"
# The disk image supports Finder drag-to-Applications. Include the same
# privileged service as a separate installer for first connection.
mkdir "$stage/image"
drag="$stage/image/AgreeVPN.app"
/usr/bin/ditto "$app" "$drag"
mv "$stage/Network.pkg" "$drag/Contents/Resources/Network.pkg"
ln -s /Applications "$stage/image/Applications"
/usr/bin/codesign --force --sign - "$drag"
/usr/bin/codesign --verify --deep --strict "$drag"
hdiutil create -quiet -volname AgreeVPN -srcfolder "$stage/image" -format UDZO "${destination%.pkg}.dmg"
hdiutil verify -quiet "${destination%.pkg}.dmg"
