# Applied per target, so googletest and the projects that embed libbmp keep
# their own flags.
function(libbmp_set_compiler_flags TARGET)
  target_compile_features(${TARGET} PUBLIC cxx_std_14)
  set_target_properties(${TARGET} PROPERTIES CXX_EXTENSIONS OFF)

  if(MSVC)
    target_compile_options(${TARGET} PRIVATE /W4)
    if(LIBBMP_WARNINGS_AS_ERRORS)
      target_compile_options(${TARGET} PRIVATE /WX)
    endif()
  else()
    target_compile_options(${TARGET} PRIVATE -Wall -Wextra -pedantic)
    if(LIBBMP_WARNINGS_AS_ERRORS)
      target_compile_options(${TARGET} PRIVATE -Werror)
    endif()
  endif()
endfunction()
