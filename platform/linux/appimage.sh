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
# Resolve the complete dependency tree, including private SONAMEs such as
# libproxy's libpxbackend. The socket-activated service outlives the FUSE mount.
bundle() {
    local dest=$1
    shift
    mkdir -p "$dest"
    ldd "$@" > build/qt-libs
    if grep '=> not found' build/qt-libs; then exit 1; fi
    awk '$2 == "=>" && $3 ~ /^\// {print $1, $3}' build/qt-libs | sort -u |
    while read -r name path; do
        case "$name" in
            libc.so.*|libm.so.*|libdl.so.*|libpthread.so.*|librt.so.*|libresolv.so.*|libutil.so.*|libgcc_s.so.*|libstdc++.so.*)
                install -Dm755 "$path" "build/isolated/lib/$name" ;;
            *) cp -L "$path" "$dest/$name" ;;
        esac
    done
}
mapfile -d '' modules < <(find "$root/plugins" "$root/qml" -type f -name '*.so*' -print0)
bundle "$root/lib" "$root/bin/AgreeVPN" "${modules[@]}"
bundle "$root/bin/runtime" "$root/bin/agreevpn-helper"
(cd "$root/bin" && ./network-version >network.version)
# Check dependency resolution with no access to the runner's installed Qt or proxy libraries.
loader=$(readelf -l "$root/bin/AgreeVPN" | sed -n 's/.*interpreter: \([^]]*\).*/\1/p')
install -Dm755 "$loader" build/isolated/loader
cp -al "$root" build/isolated/app
for target in "lib AgreeVPN" "bin/runtime agreevpn-helper"; do
    read -r libs binary <<< "$target"
    sudo chroot --userspec=65534:65534 build/isolated /loader --library-path "/app/$libs:/lib" --list "/app/bin/$binary"
done
image="dist/AgreeVPN-Linux-$ARCH.AppImage"
mksquashfs "$root" build/filesystem -all-root -noappend -no-progress -comp zstd
cat build/runtime build/filesystem > "$image"
chmod +x "$image"
"$image" --appimage-version
code=0
timeout -k 3 6 "$image" --appimage-extract-and-run -platform offscreen || code=$?
test "$code" = 124
