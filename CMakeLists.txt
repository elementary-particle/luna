cmake_minimum_required(VERSION 3.20)

project(Luna LANGUAGES C CXX)

# Enable C++20
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(LUNA_BUILD_APP "Build the Luna application" ON)
option(LUNA_BUILD_INTEGRATION_TESTS "Build real-engine integration tests" ON)
option(LUNA_BUILD_RENDERING_TESTS "Build tests using the rendering backends" ON)

option(LUNA_ENABLE_SANITIZERS
  "Enable address and undefined behavior sanitizers for supported debug builds"
  OFF)
option(LUNA_BACKEND_SKIA
  "Enable Skia - Vulkan render backend"
  ON)
option(LUNA_BACKEND_BLEND2D
  "Enable Blend2D - CPU render backend"
  ON)
option(LUNA_ENABLE_RENDER_PARITY_TEST
  "Add the render parity fuzz test to ctest"
  OFF)
option(LUNA_ENABLE_TRACY
  "Enable Tracy profiling instrumentation"
  OFF)

if(LUNA_BUILD_APP AND NOT LUNA_BACKEND_SKIA AND NOT LUNA_BACKEND_BLEND2D)
  message(FATAL_ERROR "At least one renderer backend must be enabled")
endif()

include(CTest)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")

find_package(lz4 CONFIG QUIET)
if(NOT TARGET lz4::lz4)
  find_path(LUNA_LZ4_INCLUDE_DIR lz4.h REQUIRED)
  find_library(LUNA_LZ4_LIBRARY NAMES lz4 REQUIRED)
  add_library(lz4::lz4 UNKNOWN IMPORTED)
  set_target_properties(lz4::lz4 PROPERTIES
    IMPORTED_LOCATION "${LUNA_LZ4_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${LUNA_LZ4_INCLUDE_DIR}")
endif()

if(LUNA_BUILD_APP OR BUILD_TESTING)
  add_subdirectory(vendor)
  find_package(fmt CONFIG REQUIRED)
  find_package(SDL3 CONFIG REQUIRED)
  if(LUNA_BACKEND_SKIA)
    find_package(unofficial-skia CONFIG REQUIRED)
    if(LUNA_BUILD_APP)
      find_package(VulkanHeaders CONFIG REQUIRED)
      find_package(VulkanMemoryAllocator CONFIG REQUIRED)
    endif()
  endif()
endif()

if(LUNA_BUILD_APP)
  find_package(CLI11 CONFIG REQUIRED)
  find_package(SDL3_mixer CONFIG REQUIRED)
endif()

add_subdirectory(src EXCLUDE_FROM_ALL)

add_executable(luna_pack tools/pack/main.cpp)
target_link_libraries(luna_pack PRIVATE luna_files)

if(LUNA_BUILD_APP)
  add_executable(luna src/app/main.cpp)
  target_link_libraries(luna PRIVATE luna_runtime CLI11::CLI11)
endif()

if(BUILD_TESTING)
  add_subdirectory(test)
endif()
