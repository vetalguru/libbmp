add_executable(libbmp_unit_tests ut_bmp_decoder.cpp
                                 ut_bmp_encoder.cpp)
target_link_libraries(libbmp_unit_tests PRIVATE bmp gtest_main)
libbmp_set_compiler_flags(libbmp_unit_tests)
# googletest macros need C++17 in pedantic mode, the library itself needs C++14
target_compile_features(libbmp_unit_tests PRIVATE cxx_std_17)

gtest_discover_tests(libbmp_unit_tests)
