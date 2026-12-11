#!/usr/bin/env bash
# =============================================================================
# DoDonPachi II: Bee Storm (ddp2-recomp) - Portable Windows Packaging Script
# =============================================================================
# Copies ddp2_native.exe + all required MSYS2 UCRT64 runtime DLLs (including
# SDL3.dll dynamically loaded by MSYS2's sdl2-compat SDL2.dll!) into a target
# folder so you can double-click ddp2_native.exe directly from Windows Explorer.
#
# Usage:
#   ./package_windows.sh "R:/DDP2recomp"
# =============================================================================

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${SCRIPT_DIR}/build"
TARGET_DIR="${1:-/r/DDP2recomp}"

EXE_PATH="${BUILD_DIR}/ddp2_native.exe"
if [[ ! -f "${EXE_PATH}" ]]; then
    echo "Error: ${EXE_PATH} not found. Run ./build_recomp_windows.sh first." >&2
    exit 1
fi

mkdir -p "${TARGET_DIR}"

echo "=================================================================="
echo " Packaging portable ddp2_native.exe -> ${TARGET_DIR}"
echo "=================================================================="

cp -f "${EXE_PATH}" "${TARGET_DIR}/"

copy_deps() {
    local bin="$1"
    if [[ ! -f "${bin}" ]]; then return; fi
    ldd "${bin}" | awk '/\/ucrt64\/bin\// {print $3}' | while read -r dll; do
        if [[ -f "${dll}" ]]; then
            cp -u "${dll}" "${TARGET_DIR}/"
        fi
    done
}

# Copy static PE import DLLs for ddp2_native.exe
copy_deps "${EXE_PATH}"

# MSYS2 UCRT64 uses sdl2-compat, where SDL2.dll dynamically LoadLibrary()'s SDL3.dll!
if [[ -f "/ucrt64/bin/SDL3.dll" ]]; then
    cp -u "/ucrt64/bin/SDL3.dll" "${TARGET_DIR}/"
    copy_deps "/ucrt64/bin/SDL3.dll"
fi

echo "Done! You can now double-click ${TARGET_DIR}/ddp2_native.exe in Windows Explorer."
