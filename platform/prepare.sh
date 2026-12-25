#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
dest=build
binary=xray
case "$1" in
 linux-aarch64) artifact=linux-arm64-v8a; sha=8285bb6947cd549abdee391ec022860bdf1230a410b4fc57bd2ecbedbe9c4bd6 ;;
 linux-x86_64) artifact=linux-64; sha=70d9c5eaee8950b117c1a00ee118ae1e65d3bfd4217c7447a4b37b0cb9d7d34e ;;
 macos-arm64) artifact=macos-arm64-v8a; sha=c3557df4142391c5d10e9f05ef35bd7ed5ea0bb6e6d847eeb03ec350db2f130d ;;
 macos-x86_64) artifact=macos-64; sha=feb840618e02b5df981a920f19b00222c5ff939dfde8e56ac2f7b2cf5a91e6da ;;
 android-arm64-v8a) artifact=android-arm64-v8a; sha=ba5dd0993cb79f43f061cdc786d1b01bd7476782696d787b4e43388daf129373 ;;
 android-x86_64) artifact=android-amd64; sha=f64de50be70dbb916ffc1f780e1e69f633026be41939856c6e06039c8bc1d9c3 ;;
 *) exit 1 ;;
esac
case "$1" in
 android-*) dest=platform/android/cores/${1#android-}; binary=libxray.so ;;
esac
mkdir -p "$dest"
cd "$dest"
verify(){
 if command -v sha256sum >/dev/null; then hash=$(sha256sum core.zip)
 else hash=$(shasum -a 256 core.zip); fi
 [ "${hash%% *}" = "$sha" ]
}
if ! verify 2>/dev/null; then
 curl -fLSs --retry 2 -o core.zip "https://github.com/XTLS/Xray-core/releases/download/v26.12.22/Xray-$artifact.zip"
 verify
fi
if command -v bsdtar >/dev/null; then bsdtar -xOf core.zip xray >"$binary.new"
else unzip -p core.zip xray >"$binary.new";fi
chmod 755 "$binary.new"
mv -f "$binary.new" "$binary"
