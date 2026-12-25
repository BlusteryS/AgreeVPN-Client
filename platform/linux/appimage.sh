#!/usr/bin/env bash
set -euo pipefail
export ARCH=$(uname -m)
case "$ARCH" in
  x86_64) digest=617aa77314d57c8b8e4fae9c3f0b35af7b30d5529cb69e98f64f92510ed98a46 ;;
  aarch64) digest=9a72a744d221576c9347ec074243acc5c3c7568896b12714e0e82e9f0bf47900 ;;
  *) exit 1 ;;
esac
curl -fsSL --retry 3 "https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-$ARCH" -o build/runtime
echo "$digest  build/runtime" | sha256sum --check
root=build/AppDir
mkdir -p "$root"/{lib,plugins}
cp -R build/deb/usr/lib/agreevpn "$root/bin"
cp platform/linux/AppRun "$root/"
cp build/deb/usr/share/applications/agreevpn.desktop "$root/"
cp assets/icon.png "$root/agreevpn.png"
cp assets/flags/LICENSE "$root/flags-license"
ln -s agreevpn.png "$root/.DirIcon"
plugins=$(qmake6 -query QT_INSTALL_PLUGINS)
cp -R "$(qmake6 -query QT_INSTALL_QML)" "$root/qml"
for name in platforms imageformats tls networkinformation xcbglintegrations platforminputcontexts wayland-shell-integration wayland-decoration-client wayland-graphics-integration-client wayland-egl-client-buffer-integration; do
    if [[ -d "$plugins/$name" ]]; then cp -R "$plugins/$name" "$root/plugins"; fi
done
# Keep glibc, display drivers and the graphics stack on the host.
find "$root" -name '*.so' -o -name AgreeVPN | xargs -r ldd >build/qt-libs
awk '$2 == "=>" && $3 ~ /^\// && $1 ~ /^lib(Qt6|icu|double-conversion|b2|proxy|md4c|xcb-|xkbcommon|pcre2-16|ts\.)/ {print $3}' build/qt-libs | sort -u | xargs -r cp -L -t "$root/lib"
image="dist/AgreeVPN-Linux-$ARCH.AppImage"
mksquashfs "$root" build/filesystem -all-root -noappend -no-progress -comp zstd
cat build/runtime build/filesystem > "$image"
chmod +x "$image"
"$image" --appimage-version
code=0
timeout -k 3 6 "$image" --appimage-extract-and-run -platform offscreen || code=$?
test "$code" = 124
