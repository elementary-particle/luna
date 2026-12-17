cmake_minimum_required(VERSION 3.20)
project(LunaAndroidHostTests LANGUAGES C CXX)

set(DEPS "${CMAKE_CURRENT_SOURCE_DIR}/../deps")
include(../native/Lz4.cmake)
set(LUNA_BUILD_APP OFF)
set(BUILD_TESTING OFF)
add_subdirectory(../../src luna EXCLUDE_FROM_ALL)

add_executable(package-fd-test package_fd.cpp ../native/package_fd.cpp)
target_include_directories(package-fd-test PRIVATE ../native)
target_compile_options(package-fd-test PRIVATE -UNDEBUG)
target_link_libraries(package-fd-test PRIVATE luna_files)
