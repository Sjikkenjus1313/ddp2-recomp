#!/usr/bin/env bash
# =============================================================================
# DoDonPachi II: Bee Storm (ddp2-recomp) - Windows MSYS2 UCRT64 Build Script
# =============================================================================
# Prerequisites (MSYS2 UCRT64 shell):
#   pacman -S --needed mingw-w64-ucrt-x86_64-gcc \
#                      mingw-w64-ucrt-x86_64-cmake \
#                      mingw-w64-ucrt-x86_64-ninja \
#                      mingw-w64-ucrt-x86_64-SDL2 git
#
# Usage:
#   ./build_windows.sh                          # Configure, build (Release), and run all unit tests
#   ./build_windows.sh --debug                  # Debug build
#   ./build_windows.sh --clean                  # Clean build/ first
#   ./build_windows.sh --shell [ROM_DIR]        # Build + test + launch Native PGM Shell (Milestone 2)
#   ./build_windows.sh --boot-check [ROM_DIR]   # Build + test + 240-frame headless boot verification
#   ./build_windows.sh --run [ROM_DIR]          # Build + test + launch IGS023 Tile/Sprite Viewer (M1)
#   ./build_windows.sh --verify [ROM_DIR]       # Build + test + CLI CRC32 verify only
# =============================================================================

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${SCRIPT_DIR}/build"
BUILD_TYPE="Release"
CLEAN_BUILD=0
ACTION=""
ROM_DIR=""

while [[ $# -gt 0 ]]; do
    case "$1" in
        --debug)
            BUILD_TYPE="Debug"
            shift
            ;;
        --release)
            BUILD_TYPE="Release"
            shift
            ;;
        --clean)
            CLEAN_BUILD=1
            shift
            ;;
        --run)
            ACTION="viewer"
            if [[ $# -gt 1 && "${2}" != -* ]]; then ROM_DIR="$2"; shift; fi
            shift
            ;;
        --shell)
            ACTION="shell"
            if [[ $# -gt 1 && "${2}" != -* ]]; then ROM_DIR="$2"; shift; fi
            shift
            ;;
        --boot-check)
            ACTION="boot-check"
            if [[ $# -gt 1 && "${2}" != -* ]]; then ROM_DIR="$2"; shift; fi
            shift
            ;;
        --verify)
            ACTION="verify"
            if [[ $# -gt 1 && "${2}" != -* ]]; then ROM_DIR="$2"; shift; fi
            shift
            ;;
        -h|--help)
            sed -n '2,24p' "$0"
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            exit 2
            ;;
    esac
done

echo "=================================================================="
echo " ddp2-recomp Build (MSYS2 UCRT64 / Ninja / CMake)"
echo "=================================================================="

if [[ -n "${MSYSTEM:-}" ]]; then
    echo " MSYSTEM  : ${MSYSTEM}"
    if [[ "${MSYSTEM}" != "UCRT64" ]]; then
        echo " Warning  : Expected MSYS2 UCRT64 shell (current: ${MSYSTEM})."
    fi
fi

for tool in gcc g++ cmake ninja; do
    if ! command -v "${tool}" >/dev/null 2>&1; then
        echo "Error: '${tool}' not found in PATH. Run this from MSYS2 UCRT64 shell." >&2
        exit 1
    fi
done

echo " Compiler : $(g++ --version | head -n 1)"
echo " CMake    : $(cmake --version | head -n 1)"
echo " Ninja    : $(ninja --version)"
echo " Config   : ${BUILD_TYPE}"
echo "=================================================================="

if [[ "${CLEAN_BUILD}" -eq 1 && -d "${BUILD_DIR}" ]]; then
    echo "[1/4] Cleaning ${BUILD_DIR}..."
    rm -rf "${BUILD_DIR}"
fi

echo "[2/4] Configuring with CMake + Ninja..."
cmake -S "${SCRIPT_DIR}" -B "${BUILD_DIR}" \
    -G Ninja \
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
    -DDDP2_BUILD_TESTS=ON \
    -DDDP2_BUILD_VIEWER=ON \
    -DDDP2_BUILD_SHELL=ON \
    -DDDP2_GENERATED_DIR=""

echo "[3/4] Building targets..."
cmake --build "${BUILD_DIR}" --parallel

echo "[4/4] Running automated unit tests (Milestone 1 + Milestone 2 + Milestone 3)..."
ctest --test-dir "${BUILD_DIR}" --output-on-failure

VIEWER_BIN="${BUILD_DIR}/ddp2_viewer.exe"
[[ -f "${VIEWER_BIN}" ]] || VIEWER_BIN="${BUILD_DIR}/ddp2_viewer"

SHELL_BIN="${BUILD_DIR}/ddp2_shell.exe"
[[ -f "${SHELL_BIN}" ]] || SHELL_BIN="${BUILD_DIR}/ddp2_shell"

RECOMP_BIN="${BUILD_DIR}/ddp2_recomp.exe"
[[ -f "${RECOMP_BIN}" ]] || RECOMP_BIN="${BUILD_DIR}/ddp2_recomp"

echo ""
echo "Build succeeded! Binaries:"
echo "  Recompiler (M3) : ${RECOMP_BIN}"
echo "  Shell (M2)      : ${SHELL_BIN}"
echo "  Viewer (M1)     : ${VIEWER_BIN}"
echo ""

if [[ -z "${ROM_DIR}" ]]; then
    if [[ -d "/r/DDP2recomp" ]]; then
        ROM_DIR="R:/DDP2recomp"
    elif [[ -d "R:/DDP2recomp" ]]; then
        ROM_DIR="R:/DDP2recomp"
    fi
fi

case "${ACTION}" in
    verify)
        "${VIEWER_BIN}" "${ROM_DIR:-.}" --verify-only
        ;;
    viewer)
        "${VIEWER_BIN}" "${ROM_DIR:-.}"
        ;;
    shell)
        "${SHELL_BIN}" "${ROM_DIR:-.}"
        ;;
    boot-check)
        "${SHELL_BIN}" "${ROM_DIR:-.}" --headless-frames 240
        ;;
    *)
        echo "Quick UAT commands:"
        echo "  ./build_recomp_windows.sh \"R:/DDP2recomp\" --run"
        echo "  ${SHELL_BIN} \"R:/DDP2recomp\""
        echo "  ${VIEWER_BIN} \"R:/DDP2recomp\" --verify-only"
        ;;
esac
