add_executable(libbmp_unit_tests ut_common_tests.cpp
                                 ut_foo_tests.cpp)
target_link_libraries(libbmp_unit_tests PRIVATE bmp gtest_main)
libbmp_set_compiler_flags(libbmp_unit_tests)

gtest_discover_tests(libbmp_unit_tests)
