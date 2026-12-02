cmake_minimum_required(VERSION 3.18)
project(spo C)

# android/app/src/main/cpp -> repository root
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../../../.." ABSOLUTE)

option(SPO_INTERP_ONLY "Build without the recompiled blocks (port/gen): no ROM-derived code in the library" OFF)

# SDL2, fetched by tools/build_android.sh into android/third_party (never committed)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
add_subdirectory("${REPO}/android/third_party/SDL2" SDL2-build)

set(CORE
    ${REPO}/emu/cpu.c ${REPO}/emu/spc700.c ${REPO}/emu/dsp.c ${REPO}/emu/snes.c
    ${REPO}/emu/ppu.c ${REPO}/emu/ppu_render.c)
set(FRONT
    ${REPO}/port/main.c ${REPO}/port/input.c ${REPO}/port/colors.c ${REPO}/port/menu.c
    ${REPO}/port/settings.c ${REPO}/port/audio.c ${REPO}/port/hooks.c ${REPO}/port/turbo.c
    ${REPO}/port/filter.c ${REPO}/port/rewind.c ${REPO}/port/png.c ${REPO}/port/runtime.c)

if(SPO_INTERP_ONLY)
    set(GEN "")
else()
    file(GLOB GEN "${REPO}/port/gen/*.c")
    if(NOT GEN)
        message(FATAL_ERROR "port/gen is empty: run tools/build_android.sh (it generates the code from your ROM), "
                            "or configure with SPO_INTERP_ONLY=ON")
    endif()
endif()

add_library(main SHARED ${CORE} ${FRONT} ${GEN})
target_include_directories(main PRIVATE ${REPO}/emu ${REPO}/port)
target_compile_options(main PRIVATE -O2 -Wall -Wno-unused-function -Wno-unused-parameter)
if(SPO_INTERP_ONLY)
    target_compile_definitions(main PRIVATE SPO_NO_GEN=1)
endif()
target_link_libraries(main SDL2 m log)
