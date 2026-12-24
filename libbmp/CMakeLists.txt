include(CMakePackageConfigHelpers)
include(GNUInstallDirs)

add_library(bmp src/bmp_decoder.cpp
                src/huffman.cpp)
add_library(libbmp::bmp ALIAS bmp)
target_include_directories(bmp PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/libbmp>)
libbmp_set_compiler_flags(bmp)

set(LIBBMP_CMAKE_DIR ${CMAKE_INSTALL_LIBDIR}/cmake/libbmp)

install(TARGETS bmp EXPORT libbmp-config
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES include/bmp_decoder.hpp
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/libbmp)
install(EXPORT libbmp-config NAMESPACE libbmp::
        DESTINATION ${LIBBMP_CMAKE_DIR})

write_basic_package_version_file(libbmp-config-version.cmake
                                 COMPATIBILITY SameMinorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/libbmp-config-version.cmake
        DESTINATION ${LIBBMP_CMAKE_DIR})
