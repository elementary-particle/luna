if(NOT LUNA_BUILD_APP OR NOT LUNA_BACKEND_BLEND2D
    OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(STATUS "Engine integration tests require Linux, LUNA_BUILD_APP, and Blend2D; skipping")
  return()
endif()

add_executable(luna_frame_acquisition_test frame_acquisition.cpp)
target_link_libraries(luna_frame_acquisition_test PRIVATE luna_renderers luajit::lib)
luna_register_test(luna_frame_acquisition_test integration)
set_tests_properties(luna_frame_acquisition_test PROPERTIES
  ENVIRONMENT "LUNA_BACKEND=blend2d;SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software")

# Explicit registration makes additions and expected failures reviewable.
set(engine_cases
  svg_paths
  duplicate_event
  double_take
  coroutine_error
  coroutine_error_siblings
  coroutine_error_resumed
  entry_error_queued
  filesystem_futures
  shared_future
  audio_lifetime
  manifest_entry
  native_image_gc
  image_encoding
  no_forced_lua_gc
  acquired_frame
  unfinished_frame
  returned_frame
  event_idle
  independent_signals
  display_signals
  display_unsubscribed
)
foreach(case IN LISTS engine_cases)
  set(expected 0)
  if(case MATCHES "^(coroutine_error(_siblings|_resumed)?|entry_error_queued|unfinished_frame|returned_frame)$")
    set(expected 1)
  endif()
  luna_add_test(luna_engine_${case} integration
    COMMAND "${CMAKE_COMMAND}"
      -DLUNA_APP=$<TARGET_FILE:luna>
      -DLUNA_FONT=${PROJECT_SOURCE_DIR}/test/assets/ABeeZee-Regular.ttf
      -DLUNA_CASE=${case}
      -DLUNA_EXPECTED=${expected}
      -DLUNA_WORK_DIR=${PROJECT_BINARY_DIR}/test-work/luna_engine_${case}/game
      -P ${CMAKE_CURRENT_SOURCE_DIR}/run_engine.cmake)
endforeach()
add_dependencies(luna_integration_tests luna)

find_package(Python3 COMPONENTS Interpreter REQUIRED)
find_program(LUNA_OPENSSL_TOOL openssl REQUIRED)
luna_add_test(luna_engine_http integration TIMEOUT 35
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/http_server.py"
    "$<TARGET_FILE:luna>" "${LUNA_OPENSSL_TOOL}")
