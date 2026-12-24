cmake_minimum_required(VERSION 3.16)

project(libbmp_sample LANGUAGES CXX)

# The sample can be built alone, it uses the installed library then
if(NOT TARGET libbmp::bmp)
  find_package(libbmp REQUIRED)
endif()

add_executable(sample main.cpp)
target_link_libraries(sample PRIVATE libbmp::bmp)

if(COMMAND libbmp_set_compiler_flags)
  libbmp_set_compiler_flags(sample)
endif()
