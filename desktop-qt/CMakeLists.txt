cmake_minimum_required(VERSION 3.16)
project(sonidex-qt LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Widgets Network DBus)

add_executable(sonidex-qt
    src/main.cpp
    src/mainwindow.cpp
    src/mainwindow.h
    src/pulse_capture.cpp
    src/pulse_capture.h
    src/streamer.cpp
    src/streamer.h
    src/mpris_bridge.cpp
    src/mpris_bridge.h
)

target_link_libraries(sonidex-qt PRIVATE
    Qt6::Core
    Qt6::Widgets
    Qt6::Network
    Qt6::DBus
    ${CMAKE_DL_LIBS}
)

target_compile_definitions(sonidex-qt PRIVATE
    QT_NO_DEBUG_OUTPUT
    QT_NO_CAST_FROM_ASCII
)

target_compile_options(sonidex-qt PRIVATE
    -Wall -Wextra
    $<$<CONFIG:Release>:-Os -DNDEBUG -ffunction-sections -fdata-sections>
)

target_link_options(sonidex-qt PRIVATE
    $<$<CONFIG:Release>:-Wl,--gc-sections -s>
)

install(TARGETS sonidex-qt RUNTIME DESTINATION bin)
