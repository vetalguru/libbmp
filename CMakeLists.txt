cmake_minimum_required(VERSION 3.16)

project(libbmp VERSION 0.1.0 LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  set(LIBBMP_IS_TOP_LEVEL ON)
else()
  set(LIBBMP_IS_TOP_LEVEL OFF)
endif()

option(LIBBMP_BUILD_TESTS "Build libbmp tests" ${LIBBMP_IS_TOP_LEVEL})
option(LIBBMP_BUILD_SAMPLE "Build libbmp sample" ${LIBBMP_IS_TOP_LEVEL})
option(LIBBMP_WITH_PNG "Decode PNG images embedded in BMP, needs libpng" ON)
option(LIBBMP_WITH_JPEG
       "Decode JPEG images embedded in BMP, needs libjpeg-turbo" ON)
option(LIBBMP_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

list(APPEND CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/cmake)

include(cmake/compiler_flags.cmake)

add_subdirectory(libbmp)

if(LIBBMP_BUILD_SAMPLE)
  add_subdirectory(sample)
endif()

if(LIBBMP_BUILD_TESTS)
  enable_testing()
  include(cmake/setup_googletest.cmake)
  add_subdirectory(libbmp/tests/unit_tests)
  add_subdirectory(libbmp/tests/module_tests)
endif()
