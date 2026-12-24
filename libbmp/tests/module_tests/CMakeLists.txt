add_executable(libbmp_module_tests mt_simple_2x2_24bit_bmp.cpp)
target_link_libraries(libbmp_module_tests PRIVATE bmp gtest_main)
libbmp_set_compiler_flags(libbmp_module_tests)

gtest_discover_tests(libbmp_module_tests
                     WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
