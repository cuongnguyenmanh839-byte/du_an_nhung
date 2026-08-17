cmake_minimum_required(VERSION 3.16)
project(du_an_nhung VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Kết nối với gói Qt6 Cross-compile cho Raspberry Pi
find_package(Qt6 COMPONENTS Widgets Network Sql REQUIRED)

set(SOURCES
    main.cpp
    mainwindow.cpp
    mainwindow.h
    mainwindow.ui
    logindialog.cpp
    logindialog.h
    usermanagerdialog.cpp
    usermanagerdialog.h
    devicemanagerdialog.cpp
    devicemanagerdialog.h
    statisticsdialog.cpp
    statisticsdialog.h
    realtimechartwidget.cpp
    realtimechartwidget.h
    mqttclient.cpp
    mqttclient.h
    sensordb.cpp
    sensordb.h
    userstore.cpp
    userstore.h
    resources.qrc
)

add_executable(du_an_nhung ${SOURCES})

target_link_libraries(du_an_nhung PRIVATE
    Qt6::Widgets
    Qt6::Network
    Qt6::Sql
)

install(TARGETS du_an_nhung DESTINATION bin)
