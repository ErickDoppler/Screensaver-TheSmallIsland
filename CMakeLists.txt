cmake_minimum_required(VERSION 3.25)
project(TheSmallIsland VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# SDL3 (zlib licence), linked statically: the screen saver is one file.
include(FetchContent)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON  CACHE BOOL "" FORCE)
foreach(sub TEST_LIBRARY TESTS EXAMPLES INSTALL UNINSTALL GPU RENDER CAMERA JOYSTICK HAPTIC HIDAPI SENSOR DIALOG POWER OPENGLES)
  set(SDL_${sub} OFF CACHE BOOL "" FORCE)
endforeach()
set(SDL_OPENGL ON CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3
  URL      https://github.com/libsdl-org/SDL/releases/download/release-3.4.16/SDL3-3.4.16.tar.gz
  URL_HASH SHA256=7322236cd12090c3eb40b9728be4d49c76f66ad17d04369584d4ecad5cf77c68
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(SDL3)

# The worm's skin (GLSL), embedded at build time.
set(SHADERS ${CMAKE_CURRENT_SOURCE_DIR}/src/shaders/worm_skin.glsl)
set(SHADERS_CPP ${CMAKE_CURRENT_BINARY_DIR}/gen/shaders_gen.cpp)
set(SHADERS_HPP ${CMAKE_CURRENT_BINARY_DIR}/gen/shaders_gen.hpp)
add_custom_command(
  OUTPUT  ${SHADERS_CPP} ${SHADERS_HPP}
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/gen
  COMMAND ${CMAKE_COMMAND} -DOUT_CPP=${SHADERS_CPP} -DOUT_HPP=${SHADERS_HPP}
          "-DINPUTS=${SHADERS}" -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
  DEPENDS ${SHADERS} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
  VERBATIM)

add_executable(TheSmallIsland WIN32
  src/saver/main.cpp
  src/saver/island.cpp
  src/saver/capitalgeo.cpp
  src/world/worm.cpp
  src/vr/vr.cpp
  src/render/textpage.cpp
  src/core/log.cpp
  src/core/paths.cpp
  src/core/profiler.cpp
  src/core/jobs.cpp
  src/gfx/gl.cpp
  src/gfx/mesh.cpp
  res/smallisland.rc
  ${SHADERS_CPP})
target_include_directories(TheSmallIsland PRIVATE src src/saver third_party ${CMAKE_CURRENT_BINARY_DIR}/gen)
target_compile_definitions(TheSmallIsland PRIVATE MC_VERSION="${PROJECT_VERSION}" MC_PROFILER=0 MC_DEBUG_FEATURES=0
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
target_compile_options(TheSmallIsland PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(TheSmallIsland PRIVATE SDL3::SDL3 opengl32 gdi32 user32 advapi32 shell32 ws2_32)
target_link_options(TheSmallIsland PRIVATE -static -static-libgcc -static-libstdc++ $<$<CONFIG:Release>:-s>
  -Wl,--dynamicbase -Wl,--nxcompat -Wl,--high-entropy-va -Wl,--insert-timestamp)
add_custom_command(TARGET TheSmallIsland POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:TheSmallIsland> $<TARGET_FILE_DIR:TheSmallIsland>/TheSmallIsland.scr)
