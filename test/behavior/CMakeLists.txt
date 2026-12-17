add_executable(luna_svg_path_test svg_path.cpp)
luna_register_test(luna_svg_path_test behavior)

add_executable(luna_lua_gc_test lua_gc.cpp)
target_link_libraries(luna_lua_gc_test PRIVATE luajit::lib)
luna_register_test(luna_lua_gc_test behavior TIMEOUT 30)

add_executable(luna_file_vfs_test file_vfs.cpp)
target_link_libraries(luna_file_vfs_test PRIVATE luna_files)
target_compile_definitions(luna_file_vfs_test PRIVATE LUNA_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
luna_register_test(luna_file_vfs_test behavior)

string(TOLOWER "${CMAKE_SYSTEM_NAME}" platform)
add_executable(luna_native_file_source_${platform}_test native_file_source_${platform}.cpp)
target_link_libraries(luna_native_file_source_${platform}_test PRIVATE luna_files)
luna_register_test(luna_native_file_source_${platform}_test behavior)

add_executable(luna_content_test content.cpp)
target_link_libraries(luna_content_test PRIVATE luna_content)
luna_register_test(luna_content_test behavior)

add_executable(luna_fs_test filesystem.cpp)
target_link_libraries(luna_fs_test PRIVATE luna_content)
luna_register_test(luna_fs_test behavior)

add_executable(luna_input_system_test input_system.cpp)
target_link_libraries(luna_input_system_test PRIVATE luna_lua_input)
luna_register_test(luna_input_system_test behavior)

add_executable(luna_sdl_host_test sdl_host.cpp)
target_link_libraries(luna_sdl_host_test PRIVATE luna_platform luna_input)
luna_register_test(luna_sdl_host_test behavior TIMEOUT 15)
set_tests_properties(luna_sdl_host_test PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

add_executable(luna_package_test package.cpp)
target_link_libraries(luna_package_test PRIVATE luna_files)
luna_register_test(luna_package_test behavior)

add_executable(luna_factory_test worker_pool.cpp)
target_link_libraries(luna_factory_test PRIVATE luna_async)
luna_register_test(luna_factory_test behavior TIMEOUT 15)

add_executable(luna_scheduler_test scheduler.cpp)
target_link_libraries(luna_scheduler_test PRIVATE luna_scheduler)
luna_register_test(luna_scheduler_test behavior)

add_executable(luna_display_clock_test display_clock.cpp)
target_link_libraries(luna_display_clock_test PRIVATE luna_scheduler)
luna_register_test(luna_display_clock_test behavior)

add_executable(luna_promise_test promise.cpp)
target_link_libraries(luna_promise_test PRIVATE luna_promises)
luna_register_test(luna_promise_test behavior TIMEOUT 15)

add_executable(luna_swapchain_resize_test swapchain_resize.cpp)
luna_register_test(luna_swapchain_resize_test behavior)
