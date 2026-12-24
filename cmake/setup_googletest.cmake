set(LIBBMP_GOOGLETEST_DIR ${PROJECT_SOURCE_DIR}/thirdparty/googletest
    CACHE PATH "Path to the googletest sources")

if(NOT EXISTS ${LIBBMP_GOOGLETEST_DIR}/CMakeLists.txt)
  message(FATAL_ERROR
    "googletest is not found in ${LIBBMP_GOOGLETEST_DIR}. "
    "Run 'git submodule update --init' or set LIBBMP_BUILD_TESTS=OFF.")
endif()

# Use the same runtime library as the tests on Windows
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)

add_subdirectory(${LIBBMP_GOOGLETEST_DIR} ${PROJECT_BINARY_DIR}/googletest
                 EXCLUDE_FROM_ALL)
include(GoogleTest)
