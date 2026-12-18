add_library(luna_build_options INTERFACE)
target_compile_features(luna_build_options INTERFACE cxx_std_20)
target_include_directories(luna_build_options INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")
if(LUNA_ENABLE_SANITIZERS)
  if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    message(FATAL_ERROR "LUNA_ENABLE_SANITIZERS requires Clang or GCC")
  endif()
  target_compile_options(luna_build_options INTERFACE
    $<$<CONFIG:Debug>:-fsanitize=address,undefined>
    $<$<CONFIG:Debug>:-fno-omit-frame-pointer>)
  target_link_options(luna_build_options INTERFACE
    $<$<CONFIG:Debug>:-fsanitize=address,undefined>)
endif()

add_library(luna_files STATIC fs/vfs.cpp fs/package_file_source.cpp)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR ANDROID)
  target_sources(luna_files PRIVATE fs/native/linux.cpp)
elseif(WIN32)
  target_sources(luna_files PRIVATE fs/native/windows.cpp)
else()
  message(FATAL_ERROR "Luna native file VFS supports Linux, Android and Windows only")
endif()
target_link_libraries(luna_files PUBLIC luna_build_options PRIVATE lz4::lz4)

if(NOT LUNA_BUILD_APP AND NOT BUILD_TESTING)
  return()
endif()

if(LUNA_ENABLE_TRACY)
  add_library(luna_tracy STATIC ../vendor/tracy/TracyClient.cpp)
  target_link_libraries(luna_tracy PRIVATE luna_build_options)
  target_compile_definitions(luna_tracy PUBLIC
    TRACY_ENABLE TRACY_ON_DEMAND TRACY_VK_USE_SYMBOL_TABLE
    $<$<PLATFORM_ID:Android>:TRACY_ONLY_LOCALHOST>)
else()
  add_library(luna_tracy INTERFACE)
endif()
target_include_directories(luna_tracy INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/../vendor/tracy")

add_library(luna_log STATIC log.cpp)
target_link_libraries(luna_log PUBLIC luna_build_options fmt::fmt PRIVATE SDL3::SDL3)

add_library(luna_async STATIC async/worker_pool.cpp)
target_link_libraries(luna_async PUBLIC luna_files PRIVATE fmt::fmt luna_tracy)

add_library(luna_content STATIC
  content/asset_input.cpp
  content/game_manifest.cpp
  content/game_storage.cpp
  content/lua_fs.cpp
  lua/json.cpp)
target_link_libraries(luna_content PUBLIC luna_files luajit::lib PRIVATE SDL3::SDL3 luna_tracy)

add_library(luna_scheduler STATIC runtime/scheduler.cpp runtime/display_clock.cpp)
target_link_libraries(luna_scheduler PUBLIC luna_build_options luajit::lib PRIVATE luna_tracy)

add_library(luna_promises STATIC runtime/promise.cpp)
target_link_libraries(luna_promises PUBLIC luna_scheduler luna_async PRIVATE luna_content luna_log)

add_library(luna_platform STATIC platform/sdl_host.cpp)
target_link_libraries(luna_platform PUBLIC luna_build_options SDL3::SDL3 PRIVATE luna_log)

add_library(luna_input STATIC input/input_system.cpp input/input_names.cpp)
target_link_libraries(luna_input PUBLIC luna_build_options SDL3::SDL3)

add_library(luna_lua_input STATIC input/lua_input.cpp)
target_link_libraries(luna_lua_input PUBLIC luna_input luajit::lib)

if(LUNA_BACKEND_SKIA OR LUNA_BACKEND_BLEND2D)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS render/bindings/helper.lua)
  file(READ render/bindings/helper.lua BACKEND_HELPER_LUA)
  configure_file(render/bindings/lua_helper.cpp.in lua_helper.cpp @ONLY)
  add_library(luna_render_bindings STATIC "${CMAKE_CURRENT_BINARY_DIR}/lua_helper.cpp")
  target_link_libraries(luna_render_bindings PUBLIC luna_build_options luajit::lib)
endif()

if(LUNA_BACKEND_SKIA)
  find_path(LUNA_SKIA_INCLUDE_DIR skia/core/SkCanvas.h
    HINTS "${unofficial-skia_DIR}/../../include" REQUIRED)
  add_library(luna_render_skia STATIC
    render/skia/canvas.cpp
    render/skia/font_manager.cpp
    render/skia/path.cpp
    render/skia/shader.cpp
    render/skia/text.cpp)
  target_include_directories(luna_render_skia SYSTEM PUBLIC "${LUNA_SKIA_INCLUDE_DIR}")
  target_compile_definitions(luna_render_skia INTERFACE LUNA_HAVE_BACKEND_SKIA=1)
  target_link_libraries(luna_render_skia PUBLIC luna_files
    unofficial::skia::skia unofficial::skia::modules::skparagraph
    unofficial::skia::modules::skunicode_icu)
  target_sources(luna_render_bindings PRIVATE render/skia/lua_canvas.cpp)
  target_link_libraries(luna_render_bindings PRIVATE luna_render_skia)
endif()

if(LUNA_BACKEND_BLEND2D)
  add_library(luna_render_blend2d STATIC
    render/blend2d/canvas.cpp
    render/blend2d/font_manager.cpp
    render/blend2d/path.cpp
    render/blend2d/region.cpp
    render/blend2d/shader.cpp
    render/blend2d/text.cpp)
  target_compile_definitions(luna_render_blend2d INTERFACE LUNA_HAVE_BACKEND_BLEND2D=1)
  target_link_libraries(luna_render_blend2d PUBLIC luna_files blend2d::blend2d)
  target_sources(luna_render_bindings PRIVATE render/blend2d/lua_canvas.cpp)
  target_link_libraries(luna_render_bindings PRIVATE luna_render_blend2d)
endif()

if(NOT LUNA_BUILD_APP)
  return()
endif()

add_library(luna_audio OBJECT audio/mixer.cpp)
target_link_libraries(luna_audio
  PUBLIC luna_content luna_scheduler SDL3_mixer::SDL3_mixer
  PRIVATE luna_log luna_tracy)

add_library(luna_renderers STATIC render/renderer.cpp render/renderer_factory.cpp)
target_link_libraries(luna_renderers
  PUBLIC luna_build_options SDL3::SDL3
  PRIVATE luna_render_bindings luna_content luna_log luna_tracy)

if(LUNA_BACKEND_SKIA)
  target_sources(luna_renderers PRIVATE
    render/skia/asset_loader.cpp
    render/skia/graphite_context.cpp
    render/skia/lua_renderer.cpp
    render/skia/profiling.cpp
    render/skia/renderer.cpp
    render/skia/swapchain.cpp
    render/skia/vma.cpp
    render/skia/vulkan_context.cpp)
  target_link_libraries(luna_renderers PRIVATE
    luna_render_skia Vulkan::Headers GPUOpen::VulkanMemoryAllocator)
endif()

if(LUNA_BACKEND_BLEND2D)
  target_sources(luna_renderers PRIVATE
    render/blend2d/asset_loader.cpp
    render/blend2d/lua_renderer.cpp
    render/blend2d/renderer.cpp)
  target_link_libraries(luna_renderers PRIVATE luna_render_blend2d)
endif()

find_package(CURL 7.85 REQUIRED)
add_library(luna_http STATIC net/http_client.cpp net/lua_http.cpp)
target_link_libraries(luna_http PUBLIC luna_promises PRIVATE CURL::libcurl)
if(ANDROID)
  set(ca_file "${DEPS}/mozilla-ca/cacert.pem")
  if(NOT EXISTS "${ca_file}")
    message(FATAL_ERROR "Run python3 android/prepare.py to install the CA bundle")
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ca_file}")
  file(READ "${ca_file}" LUNA_CA_PEM)
  configure_file(net/ca_bundle.h.in ca_bundle.h @ONLY)
  target_include_directories(luna_http PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
endif()

add_library(luna_runtime STATIC runtime/engine.cpp)
target_link_libraries(luna_runtime
  PUBLIC luna_audio luna_promises luna_content luna_platform luna_input luna_log luna_http
  PRIVATE luna_lua_input luna_renderers luna_tracy)
