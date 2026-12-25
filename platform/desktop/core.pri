win32 {
    CORE_BINARY = $$OUT_PWD/xray.exe
    !exists($$CORE_BINARY):error("Place the Windows Xray binary next to the helper")
    !exists($$OUT_PWD/wintun.dll):error("Place the matching Wintun driver next to the helper")
}
macx {
    CORE_BINARY = $$OUT_PWD/xray
    !exists($$CORE_BINARY):error("Place the macOS Xray binary next to the helper")
}
