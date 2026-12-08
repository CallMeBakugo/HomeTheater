QT += core gui quick qml quickcontrols2 testlib network opengl dbus sql
CONFIG += c++20 testcase link_pkgconfig
PKGCONFIG += mpv
LIBS += -lqt6keychain
TARGET = hometheater-smoke
INCLUDEPATH += ../src
SOURCES += ../src/mediarelay.cpp smoke.cpp ../src/client.cpp ../src/player.cpp ../src/theme.cpp ../src/translator.cpp
HEADERS += ../src/mediarelay.h ../src/client.h ../src/player.h ../src/theme.h ../src/translator.h
RESOURCES += ../src/resources.qrc

SOURCES += ../src/mpris.cpp
HEADERS += ../src/mpris.h

SOURCES += ../src/podcasts.cpp
HEADERS += ../src/podcasts.h

SOURCES += ../src/books.cpp ../src/accountsettings.cpp
HEADERS += ../src/books.h ../src/accountsettings.h
