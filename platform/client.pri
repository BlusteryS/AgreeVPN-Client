# Monocypher 4.0.3 (ab2b16dd619ad5f6979a4fbe69cfa324a6fcc35f)
SOURCEDIR = $$PWD/../src
MONO = $$PWD/../third_party/monocypher/src
INCLUDEPATH += $$SOURCEDIR $$MONO $$MONO/optional
SOURCES += $$MONO/monocypher.c $$MONO/optional/monocypher-ed25519.c \
           $$SOURCEDIR/Snapshot.cpp $$SOURCEDIR/Release.cpp $$SOURCEDIR/Updater.cpp
HEADERS += $$SOURCEDIR/Snapshot.h $$SOURCEDIR/Release.h $$SOURCEDIR/Updater.h
APP_VERSION = $$(NUMERIC_VERSION)
isEmpty(APP_VERSION): APP_VERSION = 1.1.3
DEFINES += AGREE_VERSION=\\\"$$APP_VERSION\\\"
