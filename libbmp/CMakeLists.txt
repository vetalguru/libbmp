include(CMakePackageConfigHelpers)
include(GNUInstallDirs)

add_library(bmp src/bmp_decoder.cpp
                src/bmp_encoder.cpp
                src/huffman.cpp)
add_library(libbmp::bmp ALIAS bmp)
target_include_directories(bmp PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/libbmp>)
libbmp_set_compiler_flags(bmp)

if(LIBBMP_WITH_PNG)
  find_package(PNG 1.6)
  if(NOT PNG_FOUND)
    message(FATAL_ERROR
      "libpng is not found, install it or set LIBBMP_WITH_PNG=OFF")
  endif()
  target_sources(bmp PRIVATE src/embedded_png.cpp)
  target_link_libraries(bmp PRIVATE PNG::PNG)
else()
  target_sources(bmp PRIVATE src/embedded_png_disabled.cpp)
endif()

if(LIBBMP_WITH_JPEG)
  find_package(TurboJPEG)
  if(NOT TurboJPEG_FOUND)
    message(FATAL_ERROR
      "libjpeg-turbo is not found, install it or set LIBBMP_WITH_JPEG=OFF")
  endif()
  target_sources(bmp PRIVATE src/embedded_jpeg.cpp)
  target_link_libraries(bmp PRIVATE TurboJPEG::TurboJPEG)
else()
  target_sources(bmp PRIVATE src/embedded_jpeg_disabled.cpp)
endif()

set(LIBBMP_CMAKE_DIR ${CMAKE_INSTALL_LIBDIR}/cmake/libbmp)

install(TARGETS bmp EXPORT libbmp-targets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES include/bmp_decoder.hpp
              include/bmp_encoder.hpp
              include/color_profile.hpp
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/libbmp)
install(EXPORT libbmp-targets NAMESPACE libbmp::
        DESTINATION ${LIBBMP_CMAKE_DIR})

configure_package_config_file(
  ${PROJECT_SOURCE_DIR}/cmake/libbmp-config.cmake.in libbmp-config.cmake
  INSTALL_DESTINATION ${LIBBMP_CMAKE_DIR})
write_basic_package_version_file(libbmp-config-version.cmake
                                 COMPATIBILITY SameMinorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/libbmp-config.cmake
              ${CMAKE_CURRENT_BINARY_DIR}/libbmp-config-version.cmake
              ${PROJECT_SOURCE_DIR}/cmake/FindTurboJPEG.cmake
        DESTINATION ${LIBBMP_CMAKE_DIR})
