#!/usr/bin/env bash
set -euo pipefail
abi=$1
export JAVA_HOME="$JAVA_HOME_17_X64"
export PATH="$JAVA_HOME/bin:$ANDROID_HOME/cmdline-tools/latest/bin:$PATH"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export ANDROID_NDK_ROOT="$ANDROID_HOME/ndk/27.2.12479018"
export ANDROID_OPENSSL_ROOT="$PWD/build/openssl"
sdkmanager "platforms;android-36" "build-tools;36.0.0" "ndk;27.2.12479018" >/dev/null
platform/prepare.sh "android-$abi"
mkdir -p build/android dist
cd build/android
"$QT_ROOT_DIR/bin/qmake" ../../AgreeVPN.pro CONFIG+=release "ANDROID_ABIS=$abi" \
    "ANDROID_VERSION_NAME=${APP_VERSION:-1.0.0}" "ANDROID_VERSION_CODE=${GITHUB_RUN_NUMBER:-1}"
make -j3 apk_install_target
"$QT_HOST_PATH/bin/androiddeployqt" --input android-AgreeVPN-deployment-settings.json \
    --output "$PWD/android-build" --release --apk "$PWD/android-build/AgreeVPN.apk"
apk=android-build/AgreeVPN.apk
for file in libxray.so libcrypto_3.so libssl_3.so; do
    unzip -tq "$apk" "lib/$abi/$file"
done
tools="$ANDROID_HOME/build-tools/36.0.0"
"$tools/zipalign" -c -P 16 4 "$apk"
# A disposable certificate for emulator tests. The publishing job signs again.
keytool -genkeypair -keystore test.p12 -alias test -storepass android -keypass android \
    -keyalg RSA -keysize 2048 -validity 7 -dname "CN=CI"
output="../../dist/AgreeVPN-Android-$abi.apk"
"$tools/apksigner" sign --v4-signing-enabled false --ks test.p12 --ks-pass pass:android --out "$output" "$apk"
"$tools/apksigner" verify "$output"
if "$tools/aapt" dump badging "$output" | grep -q '^application-debuggable'; then exit 1; fi
