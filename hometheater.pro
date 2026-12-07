QT += core gui qml quick quickcontrols2 network opengl dbus sql
CONFIG += c++20 link_pkgconfig release
PKGCONFIG += mpv
LIBS += -lqt6keychain
TARGET = hometheater
SOURCES += $$files(src/*.cpp)
HEADERS += $$files(src/*.h)
RESOURCES += src/resources.qrc
