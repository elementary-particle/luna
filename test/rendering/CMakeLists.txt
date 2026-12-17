if(LUNA_BACKEND_BLEND2D)
  add_executable(luna_blend2d_jit_masks_test blend2d_jit_masks.cpp)
  target_link_libraries(luna_blend2d_jit_masks_test PRIVATE blend2d::blend2d)
  luna_register_test(luna_blend2d_jit_masks_test rendering)

  add_executable(luna_blend2d_layer_coordinates_test blend2d_layer_coordinates.cpp)
  target_link_libraries(luna_blend2d_layer_coordinates_test PRIVATE luna_render_blend2d)
  luna_register_test(luna_blend2d_layer_coordinates_test rendering)
endif()

if(NOT LUNA_BACKEND_SKIA OR NOT LUNA_BACKEND_BLEND2D)
  message(STATUS "Cross-backend rendering tests require Skia and Blend2D; skipping")
  return()
endif()

add_library(luna_test_render_backends INTERFACE)
target_link_libraries(luna_test_render_backends INTERFACE luna_render_skia luna_render_blend2d)

add_executable(luna_paragraph_metrics_test paragraph_metrics.cpp)
target_compile_definitions(luna_paragraph_metrics_test PRIVATE
  LUNA_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_link_libraries(luna_paragraph_metrics_test PRIVATE luna_test_render_backends)
luna_register_test(luna_paragraph_metrics_test rendering)

add_executable(luna_filters_test filters.cpp)
target_link_libraries(luna_filters_test PRIVATE luna_test_render_backends luna_render_bindings)
luna_register_test(luna_filters_test rendering)

# Built on demand unless explicitly enrolled in CTest with the parity option.
add_executable(luna_render_parity EXCLUDE_FROM_ALL ../fuzz/render_parity.cpp)
target_link_libraries(luna_render_parity PRIVATE luna_test_render_backends fmt::fmt)
if(NOT LUNA_ENABLE_RENDER_PARITY_TEST)
  luna_test_executable(luna_render_parity)
endif()
