QT += quick quickcontrols2 network websockets concurrent testlib
CONFIG += c++20 console
TARGET = check-client
include(../platform/client.pri)
SOURCES += ../src/ConnectionProbe.cpp ../src/EndpointResolver.cpp check.cpp ../src/Account.cpp ../src/Profile.cpp ../src/SessionStore.cpp ../src/Tunnel.cpp ../platform/desktop/Backend.cpp
HEADERS += ../src/ConnectionProbe.h ../src/EndpointResolver.h ../src/Account.h ../src/Profile.h ../src/SubscriptionLink.h ../src/SessionStore.h ../src/Tunnel.h ../src/Backend.h
RESOURCES += ../app.qrc
HEADERS += check.h
CONFIG -= app_bundle
win32:LIBS += -ladvapi32
macx:LIBS += -framework Security

include(../platform/ci.pri)
