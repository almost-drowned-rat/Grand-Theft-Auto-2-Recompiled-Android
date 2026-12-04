# RTX REMIX mod for GTA 2 Recompiled: gta2_rtx_remix.dll (Windows x64 only), loaded by the port's mod loader
# from <game folder>/mods/rtx-remix (src/mods/gta2_mod_api.h, docs/mods.md).
#
# The graphics of gebdag/gta2-rtx-remix (MIT, LICENSE.gta2-rtx-remix) in 60plus's 64-bit form. Built with the
# same llvm-mingw toolchain as the game; C++ and its runtime stay inside this DLL (static libc++).
#
#     cmake -S examples/mods/rtx-remix -B build_rtx -G Ninja -DCMAKE_CXX_COMPILER=clang++
#     ninja -C build_rtx
cmake_minimum_required(VERSION 3.20)
project(gta2_rtx_remix CXX)

if(NOT WIN32)
    message(FATAL_ERROR "the RTX REMIX mod is Windows only (the RTX Remix runtime is a Windows d3d9.dll)")
endif()

add_library(gta2_rtx_remix SHARED
    src/mod_main.cpp
    src/host.cpp
    src/world_view.cpp
    src/log.cpp
    src/texture_store.cpp
    src/overlay.cpp
    src/live_geometry.cpp
    src/ground.cpp
    src/remix_api.cpp
    src/remix_lights.cpp
    src/synthetic_lights.cpp
    src/settings.cpp
    src/time_of_day.cpp
    src/hud_pass.cpp
    src/object_draw.cpp
    engine/camera.cpp
    engine/gta2_map.cpp
    engine/gta2_style.cpp
    engine/renderer.cpp
    engine/world_mesh.cpp)
set_target_properties(gta2_rtx_remix PROPERTIES PREFIX "" CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_include_directories(gta2_rtx_remix PRIVATE src engine deps/bridge_api ${CMAKE_CURRENT_SOURCE_DIR}/../../../src/mods)
target_compile_definitions(gta2_rtx_remix PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS WIN32_LEAN_AND_MEAN)
if(NOT MSVC)
    target_compile_options(gta2_rtx_remix PRIVATE -fms-extensions -Wno-unused-parameter -Wno-unknown-pragmas
                           -Wno-missing-field-initializers)
    target_link_options(gta2_rtx_remix PRIVATE -static -static-libgcc -static-libstdc++)
endif()
# No d3d9 import: Direct3DCreate9 comes from the Remix runtime by full path (engine/renderer.cpp); dxgi by
# LoadLibrary too (the card check).
target_link_libraries(gta2_rtx_remix PRIVATE user32 gdi32 psapi dwmapi winmm imm32)

# the mod's folder as the player unpacks it: build/mod/rtx-remix/
set(MOD_OUT ${CMAKE_BINARY_DIR}/mod/rtx-remix)
add_custom_command(TARGET gta2_rtx_remix POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${MOD_OUT}
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:gta2_rtx_remix> ${MOD_OUT}/
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/package ${MOD_OUT}
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE.gta2-rtx-remix ${MOD_OUT}/)
