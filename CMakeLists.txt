cmake_minimum_required(VERSION 3.20)
project(LearnBoy VERSION 0.2.5 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Release or Debug" FORCE)
endif()

option(LEARNBOY_BUNDLE_SDL "Download SDL3 and build it into the program" OFF)
set(LEARNBOY_SDL_TAG release-3.2.30 CACHE STRING "SDL version to download")

set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/GUI/imgui)
if(NOT EXISTS ${IMGUI_DIR}/imgui.cpp)
  message(FATAL_ERROR "Dear ImGui is missing. Run: git submodule update --init GUI/imgui")
endif()

if(NOT LEARNBOY_BUNDLE_SDL)
  find_package(SDL3 QUIET CONFIG)
  if(NOT SDL3_FOUND)
    message(STATUS "SDL3 is not installed, downloading ${LEARNBOY_SDL_TAG}")
    set(LEARNBOY_BUNDLE_SDL ON)
  endif()
endif()
if(LEARNBOY_BUNDLE_SDL)
  include(FetchContent)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG ${LEARNBOY_SDL_TAG}
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(SDL3)
  set(LEARNBOY_SDL_LIBRARY SDL3::SDL3-static)
else()
  set(LEARNBOY_SDL_LIBRARY SDL3::SDL3)
endif()

file(GLOB_RECURSE LEARNBOY_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)
list(FILTER LEARNBOY_SOURCES EXCLUDE REGEX "/src/ROM/")
file(GLOB LEARNBOY_7Z_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/lzma/*.c)
add_library(learnboy7z STATIC ${LEARNBOY_7Z_SOURCES})
target_compile_options(learnboy7z PRIVATE $<$<C_COMPILER_ID:GNU,Clang,AppleClang>:-O2 -w>)

add_executable(learnboy
  ${LEARNBOY_SOURCES}
  ${IMGUI_DIR}/imgui.cpp
  ${IMGUI_DIR}/imgui_draw.cpp
  ${IMGUI_DIR}/imgui_tables.cpp
  ${IMGUI_DIR}/imgui_widgets.cpp
  ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp
  ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(learnboy PRIVATE ${IMGUI_DIR} ${IMGUI_DIR}/backends)
target_link_libraries(learnboy PRIVATE ${LEARNBOY_SDL_LIBRARY} learnboy7z)
target_compile_options(learnboy PRIVATE
  $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall -Wextra>
  $<$<AND:$<CONFIG:Release>,$<CXX_COMPILER_ID:GNU,Clang,AppleClang>>:-O2>)
target_compile_definitions(learnboy PRIVATE $<$<NOT:$<CONFIG:Debug>>:LOG_DISABLE_DEBUG>)

set(LEARNBOY_FONTS)
foreach(font Roboto-Medium DroidSans Cousine-Regular Karla-Regular)
  list(APPEND LEARNBOY_FONTS ${IMGUI_DIR}/misc/fonts/${font}.ttf)
endforeach()
add_custom_command(TARGET learnboy POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:learnboy>/assets/fonts
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${LEARNBOY_FONTS} $<TARGET_FILE_DIR:learnboy>/assets/fonts
  VERBATIM)

set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_VENDOR "Noel Varghese")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Game Boy and Game Boy Color emulator")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/Noel-Varghese/GameBoyColor_cpp")
set(CPACK_STRIP_FILES TRUE)

if(WIN32)
  include(${CMAKE_CURRENT_SOURCE_DIR}/PLATFORM/Window/platform.cmake)
else()
  include(${CMAKE_CURRENT_SOURCE_DIR}/PLATFORM/Linux/platform.cmake)
endif()

install(TARGETS learnboy RUNTIME DESTINATION ${LEARNBOY_APP_DIR})
install(FILES ${LEARNBOY_FONTS} DESTINATION ${LEARNBOY_APP_DIR}/assets/fonts)
install(FILES README.md THIRD_PARTY_LICENSES.md DESTINATION ${LEARNBOY_DOC_DIR})
install(FILES licenses/Apache-2.0.txt licenses/OFL-1.1.txt licenses/LZMA-SDK.txt DESTINATION ${LEARNBOY_DOC_DIR}/licenses)
install(FILES ${IMGUI_DIR}/LICENSE.txt DESTINATION ${LEARNBOY_DOC_DIR}/licenses RENAME Dear-ImGui.txt)
if(LEARNBOY_BUNDLE_SDL)
  install(FILES ${sdl3_SOURCE_DIR}/LICENSE.txt DESTINATION ${LEARNBOY_DOC_DIR}/licenses RENAME SDL3.txt)
endif()

include(CPack)
