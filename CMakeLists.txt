cmake_minimum_required(VERSION 3.16)
project(snapmgr LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.7 REQUIRED COMPONENTS Widgets Xml)
find_package(PkgConfig REQUIRED)
pkg_check_modules(DEPS REQUIRED IMPORTED_TARGET libvirt spice-client-glib-2.0)

add_executable(snapmgr src/main.cpp src/mainwindow.cpp src/vm.cpp src/spiceview.cpp)
target_compile_definitions(snapmgr PRIVATE QT_NO_KEYWORDS)
target_link_libraries(snapmgr PRIVATE Qt6::Widgets Qt6::Xml PkgConfig::DEPS)
