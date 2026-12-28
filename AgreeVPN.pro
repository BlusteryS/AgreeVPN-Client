QT += quick quickcontrols2 network websockets concurrent
CONFIG += c++20
TARGET = AgreeVPN
SOURCES += src/Installer.cpp src/ConnectionProbe.cpp src/EndpointResolver.cpp src/main.cpp src/Profile.cpp src/Account.cpp src/Tunnel.cpp src/SessionStore.cpp
HEADERS += src/Installer.h src/ConnectionProbe.h src/EndpointResolver.h src/Account.h src/Tunnel.h src/Profile.h src/SubscriptionLink.h src/SessionStore.h src/Backend.h
include(platform/client.pri)
RESOURCES += app.qrc
!android:SOURCES += platform/desktop/Backend.cpp
win32 {
    RC_ICONS = $$PWD/assets/AgreeVPN.ico
    LIBS += -lshell32 -ladvapi32
}
macx {
    LIBS += -framework Security
}
android {
    SOURCES += platform/android/Backend.cpp
    ANDROID_PACKAGE_SOURCE_DIR = $$PWD/platform/android/package
    ANDROID_MIN_SDK_VERSION = 28
    ANDROID_TARGET_SDK_VERSION = 36
    # This ELF runs as a child process. Qt preloads ANDROID_EXTRA_LIBS via System.load.
    android_install:!isEmpty(ANDROID_TARGET_ARCH) {
        engine.files = $$PWD/platform/android/cores/$$ANDROID_TARGET_ARCH/libxray.so
        !exists($$engine.files):error("Run platform/prepare.sh for the selected Android ABI")
        engine.path = /libs/$$ANDROID_TARGET_ARCH
        INSTALLS += engine
    }
    !contains(QT.network_private.enabled_features, openssl-linked) {
        isEmpty(ANDROID_OPENSSL_ROOT):ANDROID_OPENSSL_ROOT = $$(ANDROID_OPENSSL_ROOT)
        !exists($$ANDROID_OPENSSL_ROOT/openssl.pri):error("Set ANDROID_OPENSSL_ROOT to the Qt android_openssl package")
        include($$ANDROID_OPENSSL_ROOT/openssl.pri)
    }
}
macx {
    core.files = $$OUT_PWD/xray $$OUT_PWD/agreevpn-helper
    core.path = Contents/MacOS
    QMAKE_BUNDLE_DATA += core
}

include(platform/ci.pri)
