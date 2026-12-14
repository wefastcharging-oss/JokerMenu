cmake_minimum_required(VERSION 3.21)
project(JokerMenu C CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "JokerMenu is x64 only")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # no VC++ redistributable needed

add_library(minhook STATIC
  third_party/minhook/src/buffer.c third_party/minhook/src/hook.c third_party/minhook/src/trampoline.c
  third_party/minhook/src/hde/hde64.c)
target_include_directories(minhook PUBLIC third_party/minhook/include)

add_library(JokerMenu SHARED
  src/main.cpp src/core/core.cpp src/core/input.cpp src/render/overlay.cpp
  src/ui/lang.cpp src/ui/menu.cpp src/features/features.cpp)
target_link_libraries(JokerMenu PRIVATE minhook)
target_compile_definitions(JokerMenu PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_compile_options(JokerMenu PRIVATE /W4 /utf-8 /permissive- /EHsc)

# The preview tool: the menu over a stand-in window, without the game.
add_executable(JokerPreview tools/preview/preview.cpp tools/preview/preview_core.cpp
  src/render/overlay.cpp src/ui/lang.cpp src/ui/menu.cpp src/features/features.cpp)
target_compile_definitions(JokerPreview PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_compile_options(JokerPreview PRIVATE /utf-8 /EHsc)
target_link_libraries(JokerPreview PRIVATE user32 gdi32)

# What goes into VODKA's mods folder: dist\mods\JokerMenu.dll and dist\mods\JokerMenu\lang\*.txt
add_custom_command(TARGET JokerMenu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_SOURCE_DIR}/dist/mods/JokerMenu/lang
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:JokerMenu> ${CMAKE_SOURCE_DIR}/dist/mods/
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/lang ${CMAKE_SOURCE_DIR}/dist/mods/JokerMenu/lang
  COMMAND ${CMAKE_COMMAND} -E remove ${CMAKE_SOURCE_DIR}/dist/mods/JokerMenu/lang/_keys.txt)
