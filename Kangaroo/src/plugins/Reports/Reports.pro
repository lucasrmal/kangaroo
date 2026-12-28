QMAKE_CXXFLAGS += -std=c++20
QT += widgets script
TARGET = Reports
TEMPLATE = lib
CONFIG += plugin
DESTDIR = ../../../plugins
INCLUDEPATH += ../../../../
SOURCES += reportsplugin.cpp categoryreport.cpp categoryreporttab.cpp flowchart.cpp
HEADERS += reportsplugin.h categoryreport.h categoryreporttab.h flowchart.h
OBJECTS_DIR = build/obj
MOC_DIR = build/moc
