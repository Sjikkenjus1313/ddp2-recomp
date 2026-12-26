cmake_minimum_required(VERSION 3.20)

project(ddp2_recomp
    VERSION 1.4.0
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
option(DDP2_BUILD_RECOMP "Build MC68000 -> C++20 static recompiler CLI (Milestone 3)" ON)
set(DDP2_GENERATED_DIR "" CACHE PATH "Path to generated/ directory produced by ddp2_recomp (builds ddp2_native when set)")

find_package(Threads REQUIRED)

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

# MC68000 & ARM7TDMI Decoder & Static Recompiler Library (Milestones 3 & 6)
add_library(ddp2_recomp_lib STATIC
    src/recomp/m68k_decoder.cpp
    src/recomp/m68k_recompiler.cpp
    src/recomp/arm7_recompiler.cpp
)
target_include_directories(ddp2_recomp_lib PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(ddp2_recomp_lib PRIVATE ddp2_warnings)

# Native IGS PGM Hardware & Tactical UI Library (Milestones 2..8)
add_library(ddp2_hw STATIC
    src/hw/v3021_rtc.cpp
    src/hw/igs023_video.cpp
    src/hw/arm7_cpu.cpp
    src/hw/igs027a_prot.cpp
    src/hw/ics2115_audio.cpp
    src/hw/pgm_machine.cpp
    src/hw/replay.cpp
    src/recomp/recomp_runtime.cpp
    src/launcher/launcher_config.cpp
    src/shell/arrange_audio.cpp
    src/shell/ddp2_gadgets.cpp
    src/shell/input_remap.cpp
    src/shell/gfx_filter.cpp
    src/shell/practice.cpp
    src/shell/soundtrack.cpp
    src/shell/scoreboard.cpp
    src/shell/i18n.cpp
    src/shell/cjk_hi_font.cpp
    src/shell/ui_theme.cpp
    src/shell/about_ui.cpp
    src/shell/gadget_ui.cpp
    src/shell/pause_ui.cpp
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
    Threads::Threads
)
target_link_libraries(ddp2_hw PRIVATE ddp2_warnings)

# Find SDL2 when building GUI executables
if(DDP2_BUILD_VIEWER OR DDP2_BUILD_SHELL OR DDP2_GENERATED_DIR)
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

# Embed custom Windows .ico resource into GUI executables (DDP2 Bee icon)
set(DDP2_WIN_ICON_RC "")
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/ddp2_icon.rc")
    set(DDP2_WIN_ICON_RC "${CMAKE_CURRENT_SOURCE_DIR}/assets/ddp2_icon.rc")
endif()

# Milestone 1: SDL2 IGS023 Tile/Sprite Viewer & ROM Verifier
if(DDP2_BUILD_VIEWER)
    add_executable(ddp2_viewer
        src/main.cpp
        src/viewer/viewer_app.cpp
        ${DDP2_WIN_ICON_RC}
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

# Milestone 2 + 4 + 6: Native IGS PGM Hardware Shell & Tactical Launcher
if(DDP2_BUILD_SHELL)
    add_executable(ddp2_shell
        src/shell_main.cpp
        src/shell/shell_app.cpp
        src/launcher/launcher_app.cpp
        ${DDP2_WIN_ICON_RC}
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

# Milestone 3a + 4 + 6: MC68000 & ARM7TDMI -> C++20 Multi-Version Static Recompiler CLI Tool
if(DDP2_BUILD_RECOMP)
    add_executable(ddp2_recomp
        src/recomp_main.cpp
    )
    target_link_libraries(ddp2_recomp PRIVATE
        ddp2_recomp_lib
        ddp2_core
        ddp2_warnings
    )
    if(MINGW)
        target_link_options(ddp2_recomp PRIVATE -mconsole)
    endif()
endif()

# Milestone 3b + 4 + 6: Statically Recompiled Native PC Executable + Multi-Version Launcher
if(DDP2_GENERATED_DIR AND EXISTS "${DDP2_GENERATED_DIR}/recomp_sources.cmake")
    include("${DDP2_GENERATED_DIR}/recomp_sources.cmake")
    add_library(ddp2_recompiled_game STATIC
        ${DDP2_RECOMP_GENERATED_SOURCES}
    )
    target_include_directories(ddp2_recompiled_game PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    # Compile generated shards at -O1 with heavy SSA passes disabled (compiles 200k+ insns in seconds, still >10x faster than 20 MHz 68000)
    if(NOT MSVC)
        target_compile_options(ddp2_recompiled_game PRIVATE -O1 -fno-tree-dominator-opts -fno-tree-fre -fno-tree-pre -fno-tree-dse)
    endif()

    add_executable(ddp2_native
        src/native_main.cpp
        src/shell/shell_app.cpp
        src/launcher/launcher_app.cpp
        ${DDP2_WIN_ICON_RC}
    )
    target_compile_definitions(ddp2_native PRIVATE SDL_MAIN_HANDLED)
    target_link_libraries(ddp2_native PRIVATE
        ddp2_recompiled_game
        ddp2_hw
        ddp2_warnings
        ${DDP2_SDL2_TARGET}
    )
    if(MINGW)
        target_link_options(ddp2_native PRIVATE -mconsole)
    endif()
    message(STATUS "DDP2 Native Recompiled Target ENABLED from: ${DDP2_GENERATED_DIR}")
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

    add_executable(ddp2_recomp_tests
        tests/test_milestone3.cpp
    )
    target_link_libraries(ddp2_recomp_tests PRIVATE
        ddp2_recomp_lib
        ddp2_hw
        ddp2_warnings
    )
    add_test(NAME milestone3_recomp_tests COMMAND ddp2_recomp_tests)

    add_executable(ddp2_launcher_tests
        tests/test_milestone4.cpp
    )
    target_link_libraries(ddp2_launcher_tests PRIVATE
        ddp2_recomp_lib
        ddp2_hw
        ddp2_warnings
    )
    add_test(NAME milestone4_launcher_tests COMMAND ddp2_launcher_tests)

    add_executable(ddp2_qol_tests
        tests/test_milestone5.cpp
    )
    target_link_libraries(ddp2_qol_tests PRIVATE
        ddp2_hw
        ddp2_warnings
    )
    add_test(NAME milestone5_qol_tests COMMAND ddp2_qol_tests)

    add_executable(ddp2_tactical_tests
        tests/test_milestone6.cpp
    )
    target_link_libraries(ddp2_tactical_tests PRIVATE
        ddp2_recomp_lib
        ddp2_hw
        ddp2_warnings
    )
    add_test(NAME milestone6_tactical_tests COMMAND ddp2_tactical_tests)

    add_executable(ddp2_v12_tests
        tests/test_milestone7.cpp
    )
    target_link_libraries(ddp2_v12_tests PRIVATE
        ddp2_hw
        ddp2_warnings
    )
    add_test(NAME milestone7_v12_tests COMMAND ddp2_v12_tests)

    add_executable(ddp2_v13_tests
        tests/test_milestone8.cpp
    )
    target_link_libraries(ddp2_v13_tests PRIVATE
        ddp2_hw
        ddp2_warnings
    )
    add_test(NAME milestone8_v13_tests COMMAND ddp2_v13_tests)
endif()
