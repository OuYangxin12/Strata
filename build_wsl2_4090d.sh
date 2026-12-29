#!/usr/bin/env bash
set -euo pipefail

# Secondary build script for WSL2 / Linux (RTX 4090D sm_89 + Ryzen 9 9950X AVX-512)
# Builds Qwen3.8-Flash-Next `strata` and cleanroom `strata-vision`.
# Usage:
#   ./build_wsl2_4090d.sh                                  # CUDA sm_89 release build
#   STRATA_ENABLE_CUDA=OFF STRATA_BUILD_TESTS=ON ./build_wsl2_4090d.sh  # CPU-only + tests
#   STRATA_BUILD_VISION=OFF ./build_wsl2_4090d.sh          # Skip strata-vision

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${BUILD_DIR:-$REPO_ROOT/build-wsl2}"
VISION_BUILD_DIR="${VISION_BUILD_DIR:-$REPO_ROOT/build-wsl2-vision}"
CUDA_ON="${STRATA_ENABLE_CUDA:-ON}"
TESTS_ON="${STRATA_BUILD_TESTS:-OFF}"
VISION_ON="${STRATA_BUILD_VISION:-ON}"
JOBS="${JOBS:-$(nproc)}"

command -v cmake >/dev/null || { echo "Error: cmake not found (sudo apt install cmake)"; exit 1; }
if [ "$CUDA_ON" = "ON" ]; then
  command -v nvcc >/dev/null || { echo "Error: nvcc not found. Install CUDA toolkit for WSL2/Linux, or pass STRATA_ENABLE_CUDA=OFF."; exit 1; }
fi

echo "==> Configuring strata engine in $BUILD_DIR (CUDA=$CUDA_ON, arch=sm_89, tests=$TESTS_ON)"
cmake -S "$REPO_ROOT/engine" -B "$BUILD_DIR" \
  -DCMAKE_BUILD_TYPE=Release \
  -DSTRATA_ENABLE_CUDA="$CUDA_ON" \
  -DCMAKE_CUDA_ARCHITECTURES=89 \
  -DSTRATA_BUILD_TESTS="$TESTS_ON"

echo "==> Building strata engine with -j$JOBS"
cmake --build "$BUILD_DIR" -j"$JOBS"

if [ "$TESTS_ON" = "ON" ]; then
  echo "==> Running Engine CTest"
  ctest --test-dir "$BUILD_DIR" --output-on-failure
fi

if [ "$VISION_ON" = "ON" ]; then
  echo "==> Configuring strata-vision in $VISION_BUILD_DIR (CUDA=$CUDA_ON, arch=sm_89, tests=$TESTS_ON)"
  cmake -S "$REPO_ROOT/terminal/tools/vision" -B "$VISION_BUILD_DIR" \
    -DCMAKE_BUILD_TYPE=Release \
    -DSTRATA_VISION_CUDA="$CUDA_ON" \
    -DCMAKE_CUDA_ARCHITECTURES=89 \
    -DSTRATA_VISION_TESTS="$TESTS_ON"

  echo "==> Building strata-vision with -j$JOBS"
  cmake --build "$VISION_BUILD_DIR" -j"$JOBS"

  if [ "$TESTS_ON" = "ON" ]; then
    echo "==> Running Vision CTest"
    ctest --test-dir "$VISION_BUILD_DIR" --output-on-failure
  fi
fi

if [ "$CUDA_ON" = "ON" ]; then
  echo ""
  echo "Build complete: $BUILD_DIR/strata"
  [ "$VISION_ON" = "ON" ] && echo "Vision reader:  $VISION_BUILD_DIR/strata-vision"
  echo "Next:"
  echo "  pip install -r terminal/requirements.txt"
  echo "  python3 serve_qwen38.py --mock --port 8080"
  echo "  python3 serve_qwen38.py --model /path/to/Qwen3.8-Flash-Next-IQ2_XS-00001-of-00002.gguf"
fi
