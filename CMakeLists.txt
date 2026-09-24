cmake_minimum_required(VERSION 3.16)
project(du_an_nhung VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# ── Loại bỏ hoàn toàn Qt6Cross khỏi mọi search path khi native build ──
if(NOT CMAKE_CROSSCOMPILING)
    # Xóa Qt6Cross khỏi PREFIX_PATH (cache + env)
    list(FILTER CMAKE_PREFIX_PATH EXCLUDE REGEX "Qt6Cross")
    list(FILTER CMAKE_FIND_ROOT_PATH EXCLUDE REGEX "Qt6Cross")
    # Bỏ qua toàn bộ thư mục Qt6Cross
    set(CMAKE_IGNORE_PATH "/home/cuong/Qt6Cross" CACHE PATH "" FORCE)
    # Reset Qt6_DIR để không dùng cached value
    set(Qt6_DIR "" CACHE PATH "" FORCE)
    unset(Qt6_DIR)

    # Chỉ tìm Qt5 native
    find_package(Qt5 REQUIRED COMPONENTS Widgets Network Sql
        PATHS /usr/lib/x86_64-linux-gnu/cmake
        NO_DEFAULT_PATH
    )
    set(QT_VERSION_MAJOR 5)
    message(STATUS "✅ Native build: dùng Qt5 tại ${Qt5_DIR}")
else()
    # Cross-compile sang Raspberry Pi → dùng Qt6
    find_package(Qt6 REQUIRED COMPONENTS Widgets Network Sql)
    set(QT_VERSION_MAJOR 6)
    message(STATUS "✅ Cross-compile mode: dùng Qt6 (Pi)")
endif()

# ── Thư mục include ──
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/src)

set(SOURCES
    src/main.cpp
    src/mainwindow.cpp
    src/mainwindow.h
    src/mainwindow.ui
    src/logindialog.cpp
    src/logindialog.h
    src/usermanagerdialog.cpp
    src/usermanagerdialog.h
    src/devicemanagerdialog.cpp
    src/devicemanagerdialog.h
    src/statisticsdialog.cpp
    src/statisticsdialog.h
    src/realtimechartwidget.cpp
    src/realtimechartwidget.h
    src/mqttclient.cpp
    src/mqttclient.h
    src/sensordb.cpp
    src/sensordb.h
    src/userstore.cpp
    src/userstore.h
    src/resources.qrc
)

add_executable(du_an_nhung ${SOURCES})

target_include_directories(du_an_nhung PRIVATE src)

target_link_libraries(du_an_nhung PRIVATE
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
    Qt${QT_VERSION_MAJOR}::Sql
)

install(TARGETS du_an_nhung DESTINATION bin)

# ── Tool chụp ảnh tự động màn hình báo cáo ──
set(TOOL_SOURCES
    tools/screenshot_generator.cpp
    src/mainwindow.cpp
    src/mainwindow.h
    src/mainwindow.ui
    src/logindialog.cpp
    src/logindialog.h
    src/usermanagerdialog.cpp
    src/usermanagerdialog.h
    src/devicemanagerdialog.cpp
    src/devicemanagerdialog.h
    src/statisticsdialog.cpp
    src/statisticsdialog.h
    src/realtimechartwidget.cpp
    src/realtimechartwidget.h
    src/mqttclient.cpp
    src/mqttclient.h
    src/sensordb.cpp
    src/sensordb.h
    src/userstore.cpp
    src/userstore.h
    src/resources.qrc
)

add_executable(generate_screenshots ${TOOL_SOURCES})
target_include_directories(generate_screenshots PRIVATE src)
target_link_libraries(generate_screenshots PRIVATE
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
    Qt${QT_VERSION_MAJOR}::Sql
)

