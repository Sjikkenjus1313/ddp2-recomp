#!/usr/bin/env bash
# =============================================================================
# DoDonPachi II: Bee Storm (ddp2-recomp) - Milestone 3 Static Recompilation
# =============================================================================
# One-command pipeline for MSYS2 UCRT64 (Windows 10/11) & Linux:
#   1. Builds ddp2_recomp (+ M1/M2/M3 unit tests)
#   2. Statically lifts your local 68000 ROMs (v102/v101/v100 + PGM BIOS) -> generated/*.cpp
#   3. Compiles generated C++20 shards in parallel -> build/ddp2_native.exe
#   4. Runs 240-frame parity check (Native Recompiled C++ vs Musashi Reference)
#
# Usage:
#   ./build_recomp_windows.sh "R:/DDP2recomp"
#   ./build_recomp_windows.sh "R:/DDP2recomp" --trace misses.txt
#   ./build_recomp_windows.sh "R:/DDP2recomp" --shards 16 --run
# =============================================================================

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${SCRIPT_DIR}/build"
GEN_DIR="${SCRIPT_DIR}/generated"
ROM_DIR="${1:-R:/DDP2recomp}"
SHARDS=32
TRACE_ARGS=()
RUN_AFTER=0
PARITY_FRAMES=240

if [[ $# -gt 0 && "${1}" != -* ]]; then
    ROM_DIR="$1"
    shift
fi

while [[ $# -gt 0 ]]; do
    case "$1" in
        --shards)
            SHARDS="$2"
            shift 2
            ;;
        --trace)
            TRACE_ARGS+=(--trace "$2")
            shift 2
            ;;
        --parity-frames)
            PARITY_FRAMES="$2"
            shift 2
            ;;
        --run)
            RUN_AFTER=1
            shift
            ;;
        -h|--help)
            sed -n '2,18p' "$0"
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            exit 2
            ;;
    esac
done

echo "=================================================================="
echo " ddp2-recomp Milestone 3: 68000 -> C++20 Static Recompilation"
echo "=================================================================="
echo " ROM Dir : ${ROM_DIR}"
echo " Output  : ${GEN_DIR}"
echo " Shards  : ${SHARDS}"
echo "=================================================================="

echo "[1/4] Building ddp2_recomp & running Milestone 1-3 unit tests..."
rm -rf "${GEN_DIR}"
"${SCRIPT_DIR}/build_windows.sh"

RECOMP_BIN="${BUILD_DIR}/ddp2_recomp.exe"
[[ -f "${RECOMP_BIN}" ]] || RECOMP_BIN="${BUILD_DIR}/ddp2_recomp"

echo ""
echo "[2/4] Statically lifting all detected MC68000 ROM versions (v102/v101/v100) to native C++20..."
"${RECOMP_BIN}" "${ROM_DIR}" -o "${GEN_DIR}" --all-versions --shards "${SHARDS}" --no-comments "${TRACE_ARGS[@]}"

echo ""
echo "[3/4] Compiling generated C++20 shards into ddp2_native (Ninja parallel)..."
cmake -S "${SCRIPT_DIR}" -B "${BUILD_DIR}" \
    -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DDDP2_GENERATED_DIR="${GEN_DIR}"
cmake --build "${BUILD_DIR}" --target ddp2_native --parallel

NATIVE_BIN="${BUILD_DIR}/ddp2_native.exe"
[[ -f "${NATIVE_BIN}" ]] || NATIVE_BIN="${BUILD_DIR}/ddp2_native"

echo ""
if [[ "${PARITY_FRAMES}" -gt 0 ]]; then
    echo "[4/4] Running ${PARITY_FRAMES}-frame Native C++ vs Musashi parity check..."
    "${NATIVE_BIN}" "${ROM_DIR}" --verify-parity "${PARITY_FRAMES}"
fi

echo ""
echo "=================================================================="
echo " Static Recompilation Complete!"
echo " Native Executable : ${NATIVE_BIN}"
echo " Launch Command    : ${NATIVE_BIN} \"${ROM_DIR}\""
echo "=================================================================="

if [[ "${RUN_AFTER}" -eq 1 ]]; then
    exec "${NATIVE_BIN}" "${ROM_DIR}"
fi
