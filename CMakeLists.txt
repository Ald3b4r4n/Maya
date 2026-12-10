cmake_minimum_required(VERSION 3.24)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" MAYA_VERSION)
string(STRIP "${MAYA_VERSION}" MAYA_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(Maya VERSION ${MAYA_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3
  GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
  GIT_TAG release-3.4.22
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(SDL3)

# Dear ImGui (MIT): launcher and in-game menu
FetchContent_Declare(imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui.git
  GIT_TAG v1.92.9
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(imgui)
add_library(imgui STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
target_link_libraries(imgui PUBLIC SDL3::SDL3-static)

# minimp3 (CC0): the game's MP3 music
FetchContent_Declare(minimp3
  GIT_REPOSITORY https://github.com/lieff/minimp3.git
  GIT_TAG 7f4620512609e5435231ffc0c8f931a945769fe5
  SOURCE_SUBDIR no-cmake)
FetchContent_MakeAvailable(minimp3)

# zstd (BSD): compresses save states
set(ZSTD_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ZSTD_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(ZSTD_BUILD_STATIC ON CACHE BOOL "" FORCE)
set(ZSTD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ZSTD_LEGACY_SUPPORT OFF CACHE BOOL "" FORCE)
set(ZSTD_MULTITHREAD_SUPPORT OFF CACHE BOOL "" FORCE)
FetchContent_Declare(zstd
  URL https://github.com/meta/zstd/releases/download/v1.6.0/zstd-1.6.0.tar.gz
  URL_HASH SHA256=2ba599ae2a257976278e7e71e998433a387bfd18aa7b78678229fd5d84f5e9b8
  SOURCE_SUBDIR build/cmake)
FetchContent_MakeAvailable(zstd)

# stb_image (public domain / MIT): decodes the menu's art (JPEG)
FetchContent_Declare(stb
  GIT_REPOSITORY https://github.com/nothings/stb.git
  GIT_TAG 6b5799bae8a1fe3792691ef4b72ae26434c3e799
  SOURCE_SUBDIR no-cmake)
FetchContent_MakeAvailable(stb)

# The game runtime: the i386 interpreter and the Windows functions the game calls.
# The Windows functions come from SR-Septerra by Roman Pauer (MIT), compiled as C++.
set(SR_SOURCES
  src/runtime/CLIB.c
  src/runtime/Game-Config.c
  src/runtime/Game-DataFiles.c
  src/runtime/Game-Memory.c
  src/runtime/Game-Patch.c
  src/runtime/Game-Registry.c
  src/runtime/Game-SoundEngine.c
  src/runtime/WinApi-dsound.c
  src/runtime/WinApi-gdi32.c
  src/runtime/WinApi-kernel32.c
  src/runtime/WinApi-winmm.c
  src/runtime/WinApi.c
  src/runtime/X86_FS_mem.c
  src/runtime/printf_x86.c)
set_source_files_properties(${SR_SOURCES} PROPERTIES LANGUAGE CXX)

add_library(mayacore STATIC
  ${SR_SOURCES}
  src/x86/cpu.cpp
  src/runtime/audio_compat.cpp
  src/runtime/bridge.cpp
  src/runtime/ddraw.cpp
  src/runtime/host.cpp
  src/runtime/mss_minimp3.cpp
  src/runtime/qtml.cpp
  src/runtime/savestate.cpp
  src/runtime/game_text.cpp
  src/runtime/user32.cpp
  ${CMAKE_BINARY_DIR}/gen/maya_ptbr.cpp)
target_include_directories(mayacore PUBLIC src PRIVATE src/runtime ${minimp3_SOURCE_DIR})
# The game's text in Brazilian Portuguese (lang/), built into the program
add_custom_command(
  OUTPUT ${CMAKE_BINARY_DIR}/gen/maya_ptbr.cpp
  COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_SOURCE_DIR}/lang/maya-ptbr.txt -DOUT=${CMAKE_BINARY_DIR}/gen/maya_ptbr.cpp
          -DNAME=kGameTextPtbr -P ${CMAKE_SOURCE_DIR}/tools/embed.cmake
  DEPENDS ${CMAKE_SOURCE_DIR}/lang/maya-ptbr.txt ${CMAKE_SOURCE_DIR}/tools/embed.cmake
  COMMENT "Embedding lang/maya-ptbr.txt")
target_link_libraries(mayacore PUBLIC SDL3::SDL3-static PRIVATE libzstd_static)
target_include_directories(mayacore PRIVATE ${zstd_SOURCE_DIR}/lib)
target_compile_definitions(mayacore PUBLIC MAYA_VERSION="${MAYA_VERSION}" PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
if(MSVC)
  # /EHs: the game's exit unwinds through the C-linkage Windows functions
  target_compile_options(mayacore PRIVATE /EHs /W3 /wd4100 /wd4244 /wd4267 /wd4996 /wd4018 /wd4146 /utf-8 /TP)
else()
  target_compile_options(mayacore PRIVATE -Wall -Wno-unused-parameter -Wno-unused-variable -Wno-unused-function
    -Wno-sign-compare -Wno-missing-field-initializers -fno-strict-aliasing)
  set_source_files_properties(${SR_SOURCES} PROPERTIES COMPILE_OPTIONS "-xc++")
endif()

if(ANDROID)
  # SDL's Java activity loads the program as libmain.so
  add_library(Maya SHARED src/main.cpp src/frontend/android.cpp)
  set_target_properties(Maya PROPERTIES OUTPUT_NAME main)
  target_link_libraries(Maya PRIVATE android log)
else()
  if(WIN32)
    add_executable(Maya src/main.cpp src/frontend/res/maya.rc)  # icon
  else()
    add_executable(Maya src/main.cpp)
  endif()
endif()
target_sources(Maya PRIVATE
  src/frontend/app.cpp
  src/frontend/cheats.cpp
  src/frontend/gpu_filters.cpp
  src/frontend/i18n.cpp
  src/frontend/config.cpp
  src/frontend/keymap.cpp
  src/frontend/touch.cpp
  src/frontend/touch_menu.cpp
  src/frontend/ui.cpp)
target_include_directories(Maya PRIVATE src ${stb_SOURCE_DIR})
target_link_libraries(Maya PRIVATE mayacore imgui)
if(MSVC)
  target_compile_options(Maya PRIVATE /utf-8 /EHsc)
endif()

if(NOT ANDROID)
  enable_testing()
  add_executable(cpu_tests tests/cpu_tests.cpp)
  target_link_libraries(cpu_tests PRIVATE mayacore)
  add_test(NAME cpu_tests COMMAND cpu_tests)
endif()
