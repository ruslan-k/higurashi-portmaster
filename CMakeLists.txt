cmake_minimum_required(VERSION 3.16)
project(higu_native LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED sdl2)
pkg_check_modules(FREETYPE REQUIRED freetype2)

# stb_vorbis compiled as C translation unit
add_library(stb_vorbis STATIC third_party/stb_vorbis.c)
target_compile_options(stb_vorbis PRIVATE -O2 -Wno-all)

# Script-only library for fast headless parse tests across all 482 scripts
add_library(higu_script STATIC
    src/script.cpp
)
target_include_directories(higu_script PUBLIC src)
target_compile_options(higu_script PRIVATE -O2 -Wall -Wextra -Wno-unused-parameter)

add_executable(higu-parsetest src/parsetest_main.cpp)
target_link_libraries(higu-parsetest PRIVATE higu_script)

# Main native runtime executable (SDL2 + OpenGL ES 2.0 + FreeType2 + stb)
add_executable(higu-native
    src/main.cpp
    src/asset_manager.cpp
    src/audio.cpp
    src/renderer.cpp
    src/engine.cpp
    src/engine_ui.cpp
)
target_include_directories(higu-native PRIVATE
    src
    third_party
    ${SDL2_INCLUDE_DIRS}
    ${FREETYPE_INCLUDE_DIRS}
)
target_link_directories(higu-native PRIVATE
    ${SDL2_LIBRARY_DIRS}
    ${FREETYPE_LIBRARY_DIRS}
)
target_link_libraries(higu-native PRIVATE
    higu_script
    stb_vorbis
    ${SDL2_LIBRARIES}
    ${FREETYPE_LIBRARIES}
    GLESv2
    m
    pthread
    dl
)
target_compile_options(higu-native PRIVATE -O2 -Wall -Wextra -Wno-unused-parameter)
