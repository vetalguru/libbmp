add_executable(libbmp_module_tests mt_bmp_suites.cpp
                                   mt_embedded_images.cpp
                                   mt_simple_2x2_24bit_bmp.cpp)
target_link_libraries(libbmp_module_tests PRIVATE bmp gtest_main)
libbmp_set_compiler_flags(libbmp_module_tests)
# googletest macros need C++17 in pedantic mode, the library itself needs C++14
target_compile_features(libbmp_module_tests PRIVATE cxx_std_17)
target_compile_definitions(libbmp_module_tests PRIVATE
  LIBBMP_TEST_WITH_PNG=$<BOOL:${LIBBMP_WITH_PNG}>
  LIBBMP_TEST_WITH_JPEG=$<BOOL:${LIBBMP_WITH_JPEG}>
  LIBBMP_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/test_data"
  LIBBMP_THIRDPARTY_DIR="${PROJECT_SOURCE_DIR}/thirdparty")

gtest_discover_tests(libbmp_module_tests)
