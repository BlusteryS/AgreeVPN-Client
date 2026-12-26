#!/usr/bin/env bash
set -euo pipefail
umask 077
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
printf '%s' "$UPDATE_SIGNING_KEY" >"$tmp/key"
unset UPDATE_SIGNING_KEY
[[ "$RELEASE_TAG" =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]]
public=$(openssl pkey -in "$tmp/key" -pubout -outform DER | tail -c 32 | xxd -p -c 32)
grep -Fq "\"$public\"" "$(dirname "$0")/../src/UpdateKey.h"
sha256sum --check SHA256SUMS
{ printf '%s\n' "$RELEASE_TAG"; cat SHA256SUMS; } >"$tmp/release"
openssl pkeyutl -sign -inkey "$tmp/key" -rawin -in "$tmp/release" -out "$tmp/sig"
openssl pkeyutl -verify -inkey "$tmp/key" -rawin -in "$tmp/release" -sigfile "$tmp/sig"
cat "$tmp/sig" "$tmp/release" >update.bin
