#!/usr/bin/env bash
set -Eeuo pipefail
app=com.tindapp.agreevpn
apk=dist/AgreeVPN-Android-x86_64.apk
adb install -r "$apk"
adb logcat -c
trap 'adb logcat -d -s AndroidRuntime:E Qt:E QtCore:E qt.qml:E libc:F' ERR
wait_focus() {
    for attempt in {1..30}; do
        if adb shell dumpsys window | grep -iE "mCurrentFocus=.*$1"; then
            return 0
        fi
        sleep 0.3
    done
    return 1
}
launch() {
    adb shell am start -W -a android.intent.action.MAIN -c android.intent.category.LAUNCHER \
        -f 0x10200000 -n "$app/.MainActivity" | grep 'Status: ok'
    wait_focus 'com.tindapp.agreevpn/.*MainActivity'
    adb shell pidof "$app"
}
launch
adb shell input keyevent KEYCODE_HOME
wait_focus 'launcher'
launch
adb shell am force-stop "$app"
launch
unzip -p "$apk" lib/x86_64/libxray.so > build/core-test
adb push build/core-test /data/local/tmp/agreevpn-core
adb shell chmod 755 /data/local/tmp/agreevpn-core
adb shell /data/local/tmp/agreevpn-core version
printf '%s\n' '{"inbounds":[{"protocol":"tun","settings":{"mtu":1400}}],"outbounds":[{"protocol":"freedom"}]}' |
    adb shell -T /data/local/tmp/agreevpn-core run -test -config stdin:
