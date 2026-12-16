# SPDX-License-Identifier: MIT
# Builds ytdlp-qt. The version here is the only one, the release workflow reads it.

cmake_minimum_required(VERSION 3.16)
project(ytdlp-qt VERSION 0.1.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network)

set(SOURCES main.cpp tools.cpp resources.qrc)
if(WIN32)
    # the icon Explorer and the taskbar show for the .exe
    list(APPEND SOURCES app.rc)
endif()

add_executable(ytdlp-qt ${SOURCES})
target_link_libraries(ytdlp-qt PRIVATE Qt6::Widgets Qt6::Network)
# no console window behind the app on Windows
set_target_properties(ytdlp-qt PROPERTIES WIN32_EXECUTABLE ON)

if(UNIX)
    include(GNUInstallDirs)
    install(TARGETS ytdlp-qt RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES ytdlp-qt.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES icon.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps RENAME ytdlp-qt.svg)
    install(FILES icon.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps RENAME ytdlp-qt.png)
endif()
