add_executable(sample main.cpp)
target_link_libraries(sample PRIVATE bmp)
libbmp_set_compiler_flags(sample)
