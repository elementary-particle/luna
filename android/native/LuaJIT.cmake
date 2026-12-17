# LuaJIT's upstream makefile builds host generators and target code separately.
# Use a private copy: generated headers/object files are architecture-specific.
include(ExternalProject)
find_program(LUNA_MAKE NAMES gmake make REQUIRED)
find_program(LUNA_HOST_CC NAMES cc clang gcc REQUIRED NO_CMAKE_FIND_ROOT_PATH)
if(ANDROID_ABI STREQUAL "arm64-v8a")
  set(LJ_TRIPLE aarch64-linux-android)
elseif(ANDROID_ABI STREQUAL "x86_64")
  set(LJ_TRIPLE x86_64-linux-android)
else()
  message(FATAL_ERROR "Luna Android currently supports arm64-v8a and x86_64")
endif()
get_filename_component(NDK_BIN "${CMAKE_C_COMPILER}" DIRECTORY)
set(LJ_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/luajit-src")
file(MAKE_DIRECTORY "${LJ_SOURCE}/src")
ExternalProject_Add(luajit_android
  SOURCE_DIR "${LJ_SOURCE}"
  DOWNLOAD_COMMAND "${CMAKE_COMMAND}" -E copy_directory
      "${LUNA_ROOT}/vendor/luajit" "${LJ_SOURCE}"
  CONFIGURE_COMMAND ""
  BUILD_IN_SOURCE TRUE
  BUILD_COMMAND "${LUNA_MAKE}" -C src libluajit.a
      "HOST_CC=${LUNA_HOST_CC}" "CC=${NDK_BIN}/${LJ_TRIPLE}${ANDROID_PLATFORM_LEVEL}-clang"
      "TARGET_AR=${CMAKE_AR} rcus" "TARGET_SYS=Linux" "BUILDMODE=static"
      "XCFLAGS=-fPIC -DLUAJIT_ENABLE_LUA52COMPAT"
  INSTALL_COMMAND ""
  BUILD_BYPRODUCTS "${LJ_SOURCE}/src/libluajit.a")
# ExternalProject's download stamp alone does not notice submodule updates.
# Resync and discard generated objects when upstream build inputs change.
file(GLOB_RECURSE LJ_SOURCE_INPUTS CONFIGURE_DEPENDS
  "${LUNA_ROOT}/vendor/luajit/src/*.c" "${LUNA_ROOT}/vendor/luajit/src/*.h"
  "${LUNA_ROOT}/vendor/luajit/src/*.lua" "${LUNA_ROOT}/vendor/luajit/src/*.dasc"
  "${LUNA_ROOT}/vendor/luajit/dynasm/*.lua" "${LUNA_ROOT}/vendor/luajit/dynasm/*.h")
execute_process(COMMAND git rev-parse --path-format=absolute --git-path HEAD
  WORKING_DIRECTORY "${LUNA_ROOT}/vendor/luajit"
  OUTPUT_VARIABLE LJ_SOURCE_HEAD OUTPUT_STRIP_TRAILING_WHITESPACE)
ExternalProject_Add_Step(luajit_android sync_sources
  COMMAND "${CMAKE_COMMAND}" -E copy_directory "${LUNA_ROOT}/vendor/luajit" "${LJ_SOURCE}"
  COMMAND "${LUNA_MAKE}" -C "${LJ_SOURCE}/src" clean
  DEPENDS ${LJ_SOURCE_INPUTS} ${LJ_SOURCE_HEAD} "${LUNA_ROOT}/vendor/luajit/src/Makefile"
  DEPENDEES download DEPENDERS configure)
add_library(luna_luajit STATIC IMPORTED GLOBAL)
set_target_properties(luna_luajit PROPERTIES
  IMPORTED_LOCATION "${LJ_SOURCE}/src/libluajit.a"
  INTERFACE_INCLUDE_DIRECTORIES "${LJ_SOURCE}/src"
  INTERFACE_LINK_LIBRARIES "m;dl")
add_dependencies(luna_luajit luajit_android)
