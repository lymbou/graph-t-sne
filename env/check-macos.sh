#!/usr/bin/env bash
# Compile and run small checks, then read the first supplied graph.
# This does not run or benchmark the t-SNE algorithm.
set -euo pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
cd "$ROOT"
BREW_PREFIX=$(brew --prefix)
OPENCILK_ROOT=${OPENCILK_ROOT:-"$ROOT/../toolchains/opencilk-3.0.0-arm64-apple-darwin24.3.0"}
APPLE_CC=$(xcrun --find clang)
APPLE_CXX=$(xcrun --find clang++)
export SDKROOT=$(xcrun --sdk macosx --show-sdk-path)
CILK_CC="$OPENCILK_ROOT/bin/clang"
CILK_CXX="$OPENCILK_ROOT/bin/clang++"
OMP_PREFIX="$BREW_PREFIX/opt/libomp"
export PATH="$BREW_PREFIX/bin:$PATH"
export PKG_CONFIG_PATH="$BREW_PREFIX/opt/libmatio/lib/pkgconfig:$BREW_PREFIX/opt/hdf5/lib/pkgconfig:${PKG_CONFIG_PATH:-}"
mkdir -p build/setup

date '+Check time: %Y-%m-%d %H:%M:%S %Z'
sw_vers
uname -m
sysctl machdep.cpu.brand_string hw.memsize hw.physicalcpu hw.logicalcpu
printf 'Repository commit: '; git rev-parse HEAD
printf 'Apple compiler: '; "$APPLE_CC" --version | head -n 1
printf 'OpenCilk compiler: '; "$CILK_CC" --version | head -n 1
printf 'matio: '; pkg-config --modversion matio
printf 'OpenMP library: %s\n' "$OMP_PREFIX"

"$APPLE_CC" -O2 -Wall -Wextra env/toolchain-smoke.c -o build/setup/sequential
"$APPLE_CC" -O2 -Wall -Wextra -DUSE_PTHREADS -pthread env/toolchain-smoke.c -o build/setup/pthreads
"$APPLE_CC" -O2 -Wall -Wextra -DUSE_OPENMP -Xpreprocessor -fopenmp \
    -I"$OMP_PREFIX/include" -L"$OMP_PREFIX/lib" -Wl,-rpath,"$OMP_PREFIX/lib" \
    env/toolchain-smoke.c -lomp -o build/setup/openmp
"$CILK_CC" -O2 -Wall -Wextra -DUSE_CILK -fopencilk env/toolchain-smoke.c -o build/setup/cilk

./build/setup/sequential
./build/setup/pthreads
OMP_NUM_THREADS=4 OMP_DYNAMIC=FALSE ./build/setup/openmp
CILK_NWORKERS=4 ./build/setup/cilk

# Check the C++ standard library as well as the C compiler.
printf '#include <vector>\nint main(){std::vector<int> v{1,2,3};return v.size()!=3;}\n' > build/setup/cxx-check.cpp
"$APPLE_CXX" -std=c++17 build/setup/cxx-check.cpp -o build/setup/apple-cxx
"$CILK_CXX" -std=c++17 -fopencilk build/setup/cxx-check.cpp -o build/setup/cilk-cxx
./build/setup/apple-cxx
./build/setup/cilk-cxx
printf 'C++17 standard library: PASS (Apple Clang and OpenCilk)\n'

make -C starter CC="$APPLE_CC"
./starter/readdata data/k49_norm_10NN
printf 'Local environment checks completed.\n'
