# HELLO, the smallest GTA 2 Recompiled mod (docs/mods.md): hello.dll on Windows, libhello.so on Linux.
#
#     cmake -S examples/mods/hello -B build_hello -G Ninja
#     ninja -C build_hello
cmake_minimum_required(VERSION 3.20)
project(gta2_mod_hello C)

add_library(hello SHARED hello.c)
target_include_directories(hello PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../../src/mods)
set_target_properties(hello PROPERTIES C_STANDARD 99 C_VISIBILITY_PRESET hidden)
if(WIN32)
    set_target_properties(hello PROPERTIES PREFIX "")   # hello.dll, not libhello.dll
    if(NOT MSVC)
        target_link_options(hello PRIVATE -static)
    endif()
endif()

# the mod's folder as the player unpacks it: build/mod/hello/
set(MOD_OUT ${CMAKE_BINARY_DIR}/mod/hello)
add_custom_command(TARGET hello POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${MOD_OUT}
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:hello> ${MOD_OUT}/
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/mod.ini ${MOD_OUT}/)
