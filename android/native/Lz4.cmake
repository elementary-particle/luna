add_library(luna_lz4 STATIC "${DEPS}/lz4/lib/lz4.c")
target_include_directories(luna_lz4 PUBLIC "${DEPS}/lz4/lib")
add_library(lz4::lz4 ALIAS luna_lz4)
