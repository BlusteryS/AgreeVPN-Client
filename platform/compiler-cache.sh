#!/usr/bin/env bash
set -euo pipefail
case "$(uname -s)-$(uname -m)" in
    Darwin-*) variant=darwin; digest=de1429cbcd37d761c5b01153aa99f6f7df7b9a6796d0bd6661bea72782954c72 ;;
    Linux-x86_64) variant=linux-x86_64-glibc; digest=239cfd2344a3de92629c7a517fea55f6d81f72bfcfae16075e6415628a57202a ;;
    Linux-aarch64) variant=linux-aarch64-glibc; digest=03e7145f444b74be668ab85b71810ab8b561fb48f12aa2e7703b090d2f3aed00 ;;
    *) exit 1 ;;
esac
cd "$RUNNER_TEMP"
archive="ccache-4.14.4-$variant"
curl -fsSL --retry 3 "https://github.com/ccache/ccache/releases/download/v4.14.4/$archive.tar.gz" -o ccache.tar.gz
echo "$digest  ccache.tar.gz" | shasum -a 256 -c -
tar xzf ccache.tar.gz "$archive/ccache"
"$archive/ccache" --version
echo "$PWD/$archive" >> "$GITHUB_PATH"
{
    echo "CCACHE_DIR=$HOME/.cache/agreevpn-ccache"
    echo "CCACHE_MAXSIZE=160M"
    echo "CCACHE_COMPILERCHECK=content"
    echo "AGREE_COMPILER_CACHE=1"
} >> "$GITHUB_ENV"
