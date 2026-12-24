add_library(bmp src/bmp_decoder.cpp
                src/foo.cpp)
target_include_directories(bmp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
libbmp_set_compiler_flags(bmp)
