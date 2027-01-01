cmake_minimum_required(VERSION 3.22)
project(LearnBoyAndroid LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../../..)
set(IMGUI_DIR ${ROOT}/GUI/imgui)

set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
add_subdirectory(${LEARNBOY_SDL_SOURCE} SDL3)

file(GLOB_RECURSE LEARNBOY_SOURCES CONFIGURE_DEPENDS ${ROOT}/src/*.cpp)
list(FILTER LEARNBOY_SOURCES EXCLUDE REGEX "/src/ROM/")
file(GLOB LEARNBOY_7Z_SOURCES CONFIGURE_DEPENDS ${ROOT}/third_party/lzma/*.c)

add_library(main SHARED
  ${LEARNBOY_SOURCES}
  ${LEARNBOY_7Z_SOURCES}
  ${ROOT}/PLATFORM/Android/mobile.cpp
  ${ROOT}/PLATFORM/Android/files.cpp
  ${ROOT}/PLATFORM/Linux/net.cpp
  ${ROOT}/PLATFORM/Linux/system.cpp
  ${IMGUI_DIR}/imgui.cpp
  ${IMGUI_DIR}/imgui_draw.cpp
  ${IMGUI_DIR}/imgui_tables.cpp
  ${IMGUI_DIR}/imgui_widgets.cpp
  ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp
  ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(main PRIVATE ${IMGUI_DIR} ${IMGUI_DIR}/backends)
target_compile_definitions(main PRIVATE LEARNBOY_MOBILE IMGUI_IMPL_OPENGL_ES3 LOG_DISABLE_DEBUG)
target_compile_options(main PRIVATE -O2 -Wall -Wextra)
set_source_files_properties(${LEARNBOY_7Z_SOURCES} PROPERTIES COMPILE_OPTIONS -w)
target_link_libraries(main PRIVATE SDL3::SDL3 GLESv3)
