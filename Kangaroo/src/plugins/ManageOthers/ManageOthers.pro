# This file is part of Kangaroo.
# Copyright (C) 2014 Lucas Rioux-Maldague
# 
# Kangaroo is free software: you can redistribute it and/or modify
# it under the terms of the GNU Lesser General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# Kangaroo is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU Lesser General Public License for more details.
#
# You should have received a copy of the GNU Lesser General Public License
# along with Kangaroo. If not, see <http://www.gnu.org/licenses/>.
#

QMAKE_CXXFLAGS += -std=c++20
QT += widgets script
TARGET = ManageOthers
TEMPLATE = lib
CONFIG       += plugin
DESTDIR = ../../../plugins
INCLUDEPATH += ../../../../
SOURCES += manageothersplugin.cpp \
    managerwidget.cpp \
    formeditsecurity.cpp \
    formeditcurrency.cpp \
    formeditinstitutionpayee.cpp \
    formpayeetransactions.cpp \
    formmerge.cpp \
    formaddrate.cpp
HEADERS += manageothersplugin.h \
    managerwidget.h \
    formeditsecurity.h \
    formeditcurrency.h \
    formeditinstitutionpayee.h \
    formpayeetransactions.h \
    formmerge.h \
    formaddrate.h

OBJECTS_DIR = build/obj
MOC_DIR = build/moc
UI_DIR = build/ui
