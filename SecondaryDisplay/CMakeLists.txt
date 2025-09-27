cmake_minimum_required(VERSION 3.14)

project(SecondaryDisplay LANGUAGES C)

find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBDRM REQUIRED IMPORTED_TARGET libdrm)

set(CMAKE_C_STANDARD 99)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(SecondaryDisplay SecondaryDisplay.c)
target_link_libraries(SecondaryDisplay PRIVATE PkgConfig::LIBDRM)

add_executable(CheckOverlay CheckOverlay.c)
target_link_libraries(CheckOverlay PRIVATE PkgConfig::LIBDRM)
