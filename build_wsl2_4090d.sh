#!/usr/bin/env bash
set -euo pipefail

# Secondary build script for WSL2 / Linux (RTX 4090D sm_89 + Ryzen 9 9950X AVX-512)
# Usage:
#   ./build_wsl2_4090d.sh                     # CUDA sm_89 release build
#   STRATA_ENABLE_CUDA=OFF ./build_wsl2_4090d.sh   # CPU-only host library build
#   STRATA_BUILD_TESTS=ON  ./build_wsl2_4090d.sh   # Include unit tests

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${BUILD_DIR:-$REPO_ROOT/build-wsl2}"
CUDA_ON="${STRATA_ENABLE_CUDA:-ON}"
TESTS_ON="${STRATA_BUILD_TESTS:-OFF}"
JOBS="${JOBS:-$(nproc)}"

command -v cmake >/dev/null || { echo "Error: cmake not found (sudo apt install cmake)"; exit 1; }
if [ "$CUDA_ON" = "ON" ]; then
  command -v nvcc >/dev/null || { echo "Error: nvcc not found. Install CUDA toolkit for WSL2/Linux, or pass STRATA_ENABLE_CUDA=OFF for host-only build."; exit 1; }
fi

echo "==> Configuring strata-dsv41 in $BUILD_DIR (CUDA=$CUDA_ON, arch=sm_89, tests=$TESTS_ON)"
cmake -S "$REPO_ROOT/engine" -B "$BUILD_DIR" \
  -DCMAKE_BUILD_TYPE=Release \
  -DSTRATA_ENABLE_CUDA="$CUDA_ON" \
  -DCMAKE_CUDA_ARCHITECTURES=89 \
  -DSTRATA_BUILD_TESTS="$TESTS_ON"

echo "==> Building with -j$JOBS"
cmake --build "$BUILD_DIR" -j"$JOBS"

if [ "$TESTS_ON" = "ON" ]; then
  echo "==> Running CTest"
  ctest --test-dir "$BUILD_DIR" --output-on-failure
fi

if [ "$CUDA_ON" = "ON" ]; then
  echo ""
  echo "Build complete: $BUILD_DIR/strata-dsv41"
  echo "Next:"
  echo "  pip install -r terminal/requirements.txt"
  echo "  python3 serve_ds41.py --mock --port 8080"
  echo "  python3 serve_ds41.py --model /path/to/DeepSeek-V4.1-Flash.gguf --engram /path/to/engram.gguf"
fi
