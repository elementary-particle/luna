cmake_minimum_required(VERSION 3.24)
project(LunaAndroid LANGUAGES C CXX)
if(NOT ANDROID)
  message(FATAL_ERROR "Use the Android NDK toolchain or build through Gradle")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
get_filename_component(LUNA_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(DEPS "${LUNA_ROOT}/android/deps")
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${DEPS}/SDL" sdl EXCLUDE_FROM_ALL)
# Embedded decoders avoid system codec dependencies on Android.
set(SDLMIXER_VENDORED OFF CACHE BOOL "" FORCE)
set(SDLMIXER_DEPS_SHARED OFF CACHE BOOL "" FORCE)
set(SDLMIXER_STRICT ON CACHE BOOL "" FORCE)
foreach(feature FLAC GME MOD MIDI OPUS WAVPACK VORBIS_VORBISFILE VORBIS_TREMOR MP3_MPG123)
  set(SDLMIXER_${feature} OFF CACHE BOOL "" FORCE)
endforeach()
set(SDLMIXER_MP3_DRMP3 ON CACHE BOOL "" FORCE)
set(SDLMIXER_VORBIS_STB ON CACHE BOOL "" FORCE)
set(SDLMIXER_TESTS OFF CACHE BOOL "" FORCE)
set(SDLMIXER_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory("${DEPS}/SDL_mixer" mixer EXCLUDE_FROM_ALL)
add_subdirectory("${DEPS}/fmt" fmt EXCLUDE_FROM_ALL)
add_library(luna_lz4 STATIC "${DEPS}/lz4/lib/lz4.c")
target_include_directories(luna_lz4 PUBLIC "${DEPS}/lz4/lib")
set(ASMJIT_DIR "${LUNA_ROOT}/vendor/asmjit" CACHE PATH "" FORCE)
set(BLEND2D_STATIC ON CACHE BOOL "" FORCE)
set(BLEND2D_NO_STDCXX OFF CACHE BOOL "" FORCE)
add_subdirectory("${LUNA_ROOT}/vendor/blend2d" blend2d EXCLUDE_FROM_ALL)
include(LuaJIT.cmake)
file(READ "${LUNA_ROOT}/src/backend/helper.lua" BACKEND_HELPER_LUA)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${LUNA_ROOT}/src/backend/helper.lua")
configure_file("${LUNA_ROOT}/src/backend/lua_helper.cpp.in" lua_helper.cpp @ONLY)
set(SOURCES engine factory input_system log lua_json mixer file_vfs package_file_source
    native_file_source_linux renderer_interface renderer_factory vfs
    blend2d/canvas blend2d/enums blend2d/font_manager blend2d/path blend2d/region
    blend2d/renderer blend2d/shader blend2d/text)
list(TRANSFORM SOURCES PREPEND "${LUNA_ROOT}/src/")
list(TRANSFORM SOURCES APPEND ".cpp")
add_library(main SHARED main.cpp package_fd.cpp ${SOURCES} "${CMAKE_CURRENT_BINARY_DIR}/lua_helper.cpp")
target_include_directories(main PRIVATE "${LUNA_ROOT}/src" "${LUNA_ROOT}/vendor/tracy")
target_compile_definitions(main PRIVATE LUNA_HAVE_BACKEND_BLEND2D=1)
target_link_libraries(main PRIVATE SDL3::SDL3 SDL3_mixer::SDL3_mixer
    fmt::fmt luna_lz4 luna_luajit blend2d::blend2d log android)

# Skia uses the same pinned vcpkg overlay as the desktop build. Dependencies are
# prepared separately so Gradle never downloads or compiles them at configure time.
if(ANDROID_ABI STREQUAL "arm64-v8a")
  set(SKIA_TRIPLET arm64-android-luna)
elseif(ANDROID_ABI STREQUAL "x86_64")
  set(SKIA_TRIPLET x64-android-luna)
else()
  message(FATAL_ERROR "Unsupported Skia Android ABI: ${ANDROID_ABI}")
endif()
set(SKIA_PREFIX "${DEPS}/skia-installed/${ANDROID_ABI}/${SKIA_TRIPLET}")
if(NOT EXISTS "${SKIA_PREFIX}/share/unofficial-skia/unofficial-skia-config.cmake")
  message(FATAL_ERROR "Run python3 android/prepare-skia.py before building")
endif()
list(PREPEND CMAKE_FIND_ROOT_PATH "${SKIA_PREFIX}")
list(PREPEND CMAKE_PREFIX_PATH "${SKIA_PREFIX}")
# Dependencies are built in release mode, including their exported link interfaces.
set(CMAKE_MAP_IMPORTED_CONFIG_DEBUG Release)
find_package(VulkanHeaders CONFIG REQUIRED)
find_package(VulkanMemoryAllocator CONFIG REQUIRED)
find_package(unofficial-skia CONFIG REQUIRED)
# The pinned vcpkg Skia exporter guards release interfaces with NOT CONFIG:DEBUG,
# which suppresses dependencies even when Debug maps to the sole Release binary.
# These Android installs contain only Release; use its interface in every APK.
get_filename_component(SKIA_NDK_BIN "${CMAKE_CXX_COMPILER}" DIRECTORY)
get_filename_component(SKIA_HOST_CXX "${SKIA_NDK_BIN}/../lib/libc++.so" ABSOLUTE)
get_property(SKIA_IMPORTED_TARGETS DIRECTORY PROPERTY IMPORTED_TARGETS)
foreach(SKIA_TARGET IN LISTS SKIA_IMPORTED_TARGETS)
  if(SKIA_TARGET MATCHES "^unofficial::skia::")
    foreach(SKIA_PROPERTY INTERFACE_LINK_LIBRARIES INTERFACE_COMPILE_DEFINITIONS)
      get_target_property(SKIA_INTERFACE "${SKIA_TARGET}" "${SKIA_PROPERTY}")
      if(SKIA_INTERFACE)
        string(REPLACE "$<NOT:$<CONFIG:DEBUG>>" "1" SKIA_INTERFACE "${SKIA_INTERFACE}")
        # Skia's exporter can resolve "c++" to the NDK compiler's host runtime.
        # Android already supplies the matching shared runtime through ANDROID_STL.
        string(REPLACE "${SKIA_HOST_CXX}" "c++_shared" SKIA_INTERFACE "${SKIA_INTERFACE}")
        set_property(TARGET "${SKIA_TARGET}" PROPERTY "${SKIA_PROPERTY}" "${SKIA_INTERFACE}")
      endif()
    endforeach()
  endif()
endforeach()
target_compile_definitions(main PRIVATE LUNA_HAVE_BACKEND_SKIA=1 SK_RELEASE)
target_sources(main PRIVATE
  "${LUNA_ROOT}/src/skia/canvas.cpp"
  "${LUNA_ROOT}/src/skia/enums.cpp"
  "${LUNA_ROOT}/src/skia/font_manager.cpp"
  "${LUNA_ROOT}/src/skia/path.cpp"
  "${LUNA_ROOT}/src/skia/renderer.cpp"
  "${LUNA_ROOT}/src/skia/shader.cpp"
  "${LUNA_ROOT}/src/skia/text.cpp"
  "${LUNA_ROOT}/src/skia/vma.cpp")
target_link_libraries(main PRIVATE Vulkan::Headers GPUOpen::VulkanMemoryAllocator
  unofficial::skia::skia unofficial::skia::modules::skparagraph
  unofficial::skia::modules::skunicode_icu)
