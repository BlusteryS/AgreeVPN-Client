QT -= gui
QT += core network
CONFIG += console c++20
CONFIG -= app_bundle
TARGET = agreevpn-helper
SOURCES += helper.cpp ../../src/Profile.cpp
INCLUDEPATH += ../../src
linux {
  !exists($$OUT_PWD/xray):error("Install the verified Xray core first")
  HASH = $$system(sha256sum $$OUT_PWD/xray | cut -c1-64)
  DEFINES += CORE_HASH=\\\"$$HASH\\\"
}
macx {
    LIBS += -framework SystemConfiguration -framework CoreFoundation
    QMAKE_RPATHDIR += @executable_path/../Frameworks
}
include(core.pri)
win32 {
    SOURCES += ../windows/Service.cpp ../windows/Install.cpp
    LIBS += -ladvapi32 -luser32
}

include(../ci.pri)
