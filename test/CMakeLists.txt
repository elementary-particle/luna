# Test suites share a flat source layout and stable executable names.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
add_custom_target(luna_behavior_tests)
add_custom_target(luna_rendering_tests)

function(luna_register_test target suite)
  add_test(NAME ${target} COMMAND ${target})
  set_tests_properties(${target} PROPERTIES
    LABELS "${suite}" TIMEOUT 60
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
  add_dependencies(luna_${suite}_tests ${target})
  # Several existing tests use assert for both checks and Lua calls.
  if(MSVC)
    target_compile_options(${target} PRIVATE /UNDEBUG)
  else()
    target_compile_options(${target} PRIVATE -UNDEBUG)
  endif()
endfunction()

include(behavior.cmake)
if(LUNA_BUILD_RENDERING_TESTS AND LUNA_BACKEND_BLEND2D)
  add_executable(luna_blend2d_jit_masks_test blend2d_jit_masks.cpp)
  target_link_libraries(luna_blend2d_jit_masks_test PRIVATE blend2d::blend2d)
  luna_register_test(luna_blend2d_jit_masks_test rendering)
  add_executable(luna_blend2d_layer_coordinates_test
    blend2d_layer_coordinates.cpp
    ${PROJECT_SOURCE_DIR}/src/blend2d/canvas.cpp
    ${PROJECT_SOURCE_DIR}/src/blend2d/shader.cpp
    ${PROJECT_SOURCE_DIR}/src/blend2d/region.cpp
    ${PROJECT_SOURCE_DIR}/src/blend2d/enums.cpp)
  target_include_directories(luna_blend2d_layer_coordinates_test PRIVATE ${PROJECT_SOURCE_DIR}/src)
  target_link_libraries(luna_blend2d_layer_coordinates_test PRIVATE blend2d::blend2d luajit::lib)
  luna_register_test(luna_blend2d_layer_coordinates_test rendering)
endif()
if(LUNA_BUILD_RENDERING_TESTS)
  if(LUNA_BACKEND_SKIA AND LUNA_BACKEND_BLEND2D)
    include(rendering.cmake)
  else()
    message(STATUS "Rendering tests require both Skia and Blend2D; skipping")
  endif()
endif()

# Exercise the real engine with SDL's dummy drivers on Linux.
if(LUNA_BUILD_APP AND LUNA_BUILD_RENDERING_TESTS AND LUNA_BACKEND_BLEND2D
    AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_test(NAME luna_engine_test COMMAND ${CMAKE_COMMAND}
    -DLUNA_APP=$<TARGET_FILE:luna>
    -DLUNA_FONT=${CMAKE_CURRENT_SOURCE_DIR}/assets/ABeeZee-Regular.ttf
    -P ${CMAKE_CURRENT_SOURCE_DIR}/engine.cmake)
  set_tests_properties(luna_engine_test PROPERTIES LABELS rendering TIMEOUT 60
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
  add_dependencies(luna_rendering_tests luna)
endif()

# Manual CPU kernel timing tool; not a pass/fail performance test.
if(LUNA_BUILD_RENDERING_TESTS)
  add_executable(luna_filters_bench filters_bench.cpp)
  target_include_directories(luna_filters_bench PRIVATE ${PROJECT_SOURCE_DIR}/src)
endif()
