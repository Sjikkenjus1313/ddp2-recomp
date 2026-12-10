cmake_minimum_required(VERSION 3.20)

project(ddp2_recomp
    VERSION 0.1.0
    DESCRIPTION "DoDonPachi II: Bee Storm native PC static recompilation project"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Export compile_commands.json for IDE tooling
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Options
option(DDP2_BUILD_TESTS "Build automated unit tests" ON)
option(DDP2_BUILD_VIEWER "Build SDL2 IGS023 tile/sprite viewer" ON)

# Warning flags
add_library(ddp2_warnings INTERFACE)
if(MSVC)
    target_compile_options(ddp2_warnings INTERFACE /W4)
else()
    target_compile_options(ddp2_warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

# Core ROM & IGS023 library (no SDL2 dependency — cleanly testable headless)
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

# SDL2 IGS023 Tile/Sprite Viewer (Milestone 1 executable)
if(DDP2_BUILD_VIEWER)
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

    # On Windows MSYS2/MinGW, keep console subsystem so CLI verification reports print directly
    if(MINGW)
        target_link_options(ddp2_viewer PRIVATE -mconsole)
    endif()
endif()

# Unit Tests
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
endif()
