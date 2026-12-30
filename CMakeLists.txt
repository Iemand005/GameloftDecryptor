cmake_minimum_required(VERSION 3.16)
project(asphalt8 VERSION 1.0 LANGUAGES CXX)

# Default to an optimised build.
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Header-only XTEA.
add_library(xtea INTERFACE)
target_include_directories(xtea INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
  $<INSTALL_INTERFACE:include>)
target_compile_features(xtea INTERFACE cxx_std_20)

# Save codec. Static by default; -DBUILD_SHARED_LIBS=ON for shared.
add_library(asphalt8 asphalt8.cpp)
target_link_libraries(asphalt8 PUBLIC xtea)

add_executable(a8tool a8tool.cpp)
target_link_libraries(a8tool PRIVATE asphalt8)

foreach(target asphalt8 a8tool)
  set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /utf-8)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endforeach()

# Windows-only editor (MSVC or MinGW).
if(WIN32)
  add_executable(a8gui WIN32 a8gui.cpp)
  target_link_libraries(a8gui PRIVATE asphalt8 comctl32 comdlg32 shell32)
  target_compile_definitions(a8gui PRIVATE UNICODE _UNICODE NOMINMAX)
  if(MSVC)
    target_sources(a8gui PRIVATE a8gui.manifest)
  endif()
  if(MINGW)
    enable_language(RC)
    target_sources(a8gui PRIVATE a8gui.rc)
    target_link_options(a8gui PRIVATE -municode -static)
  endif()
  install(TARGETS a8gui)
endif()

include(GNUInstallDirs)
install(TARGETS a8tool asphalt8 xtea)
install(FILES asphalt8.hpp xtea.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
