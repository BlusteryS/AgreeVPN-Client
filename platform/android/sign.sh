#!/usr/bin/env bash
set -euo pipefail
keystore=$(mktemp)
trap 'rm -- "$keystore"' EXIT
printf '%s' "$ANDROID_KEYSTORE" | base64 --decode >"$keystore"
unset ANDROID_KEYSTORE
if [[ ! -x "$ANDROID_HOME/build-tools/36.0.0/apksigner" ]]; then "$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager" "build-tools;36.0.0" >/dev/null; fi
signer="$ANDROID_HOME/build-tools/36.0.0/apksigner"
for apk in files/AgreeVPN-Android-*.apk; do
    "$signer" sign --ks "$keystore" --ks-key-alias agreevpn --ks-pass env:ANDROID_STORE_PASSWORD --v4-signing-enabled false "$apk"
    "$signer" verify --verbose --print-certs "$apk"
done
