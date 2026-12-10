cmake_minimum_required(VERSION 3.20)

project(ddp2_recomp
    VERSION 0.2.0
    DESCRIPTION "DoDonPachi II: Bee Storm native PC static recompilation project"
    LANGUAGES C CXX
)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Export compile_commands.json for IDE tooling
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Options
option(DDP2_BUILD_TESTS  "Build automated unit tests" ON)
option(DDP2_BUILD_VIEWER "Build SDL2 IGS023 tile/sprite viewer (Milestone 1)" ON)
option(DDP2_BUILD_SHELL  "Build SDL2 native IGS PGM hardware shell (Milestone 2)" ON)

# Warning flags for project code
add_library(ddp2_warnings INTERFACE)
if(MSVC)
    target_compile_options(ddp2_warnings INTERFACE /W4)
else()
    target_compile_options(ddp2_warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

# Vendored Musashi MC68000 reference core (MIT license, C11, warnings suppressed)
add_library(musashi STATIC
    third_party/musashi/m68kcpu.c
    third_party/musashi/m68kops.c
    third_party/musashi/m68kdasm.c
    third_party/musashi/softfloat/softfloat.c
)
target_include_directories(musashi PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/musashi
)
if(MSVC)
    target_compile_options(musashi PRIVATE /W0)
else()
    target_compile_options(musashi PRIVATE -w)
endif()

# Core ROM & IGS023 tile/sprite library (no SDL2 dependency)
add_library(ddp2_core STATIC
    src/rom/crc32.cpp
    src/rom/zip_reader.cpp
    src/rom/rom_manifest.cpp
    src/rom/rom_loader.cpp
    src/video/igs023_gfx.cpp
)
target_include_directories(ddp2_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(ddp2_core PRIVATE ddp2_warnings)

# Native IGS PGM Hardware Library (Milestone 2 — shared with Milestone 3 static recompiler!)
add_library(ddp2_hw STATIC
    src/hw/v3021_rtc.cpp
    src/hw/igs023_video.cpp
    src/hw/arm7_cpu.cpp
    src/hw/igs027a_prot.cpp
    src/hw/ics2115_audio.cpp
    src/hw/pgm_machine.cpp
)
target_include_directories(ddp2_hw PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_include_directories(ddp2_hw PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/chips
)
target_link_libraries(ddp2_hw PUBLIC
    ddp2_core
    musashi
)
target_link_libraries(ddp2_hw PRIVATE ddp2_warnings)

# Find SDL2 when building GUI executables
if(DDP2_BUILD_VIEWER OR DDP2_BUILD_SHELL)
    find_package(SDL2 CONFIG QUIET)
    if(SDL2_FOUND)
        if(TARGET SDL2::SDL2)
            set(DDP2_SDL2_TARGET SDL2::SDL2)
        elseif(TARGET SDL2::SDL2-static)
            set(DDP2_SDL2_TARGET SDL2::SDL2-static)
        endif()
    endif()

    if(NOT DDP2_SDL2_TARGET)
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
        set(DDP2_SDL2_TARGET PkgConfig::SDL2)
    endif()
endif()

# Milestone 1: SDL2 IGS023 Tile/Sprite Viewer & ROM Verifier
if(DDP2_BUILD_VIEWER)
    add_executable(ddp2_viewer
        src/main.cpp
        src/viewer/viewer_app.cpp
    )
    target_compile_definitions(ddp2_viewer PRIVATE SDL_MAIN_HANDLED)
    target_link_libraries(ddp2_viewer PRIVATE
        ddp2_core
        ddp2_warnings
        ${DDP2_SDL2_TARGET}
    )
    if(MINGW)
        target_link_options(ddp2_viewer PRIVATE -mconsole)
    endif()
endif()

# Milestone 2: Native IGS PGM Hardware Shell & Boot Verifier
if(DDP2_BUILD_SHELL)
    add_executable(ddp2_shell
        src/shell_main.cpp
        src/shell/shell_app.cpp
    )
    target_compile_definitions(ddp2_shell PRIVATE SDL_MAIN_HANDLED)
    target_link_libraries(ddp2_shell PRIVATE
        ddp2_hw
        ddp2_warnings
        ${DDP2_SDL2_TARGET}
    )
    if(MINGW)
        target_link_options(ddp2_shell PRIVATE -mconsole)
    endif()
endif()

# Automated Unit Tests
if(DDP2_BUILD_TESTS)
    enable_testing()

    add_executable(ddp2_tests
        tests/test_milestone1.cpp
    )
    target_link_libraries(ddp2_tests PRIVATE
        ddp2_core
        ddp2_warnings
    )
    add_test(NAME milestone1_unit_tests COMMAND ddp2_tests)

    add_executable(ddp2_hw_tests
        tests/test_milestone2.cpp
    )
    target_link_libraries(ddp2_hw_tests PRIVATE
        ddp2_hw
        ddp2_warnings
    )
    add_test(NAME milestone2_hw_tests COMMAND ddp2_hw_tests)
endif()
