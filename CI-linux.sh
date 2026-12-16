#!/bin/bash

# set -o verbose

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"

# Check versions
cmake --version
ninja --version
pandoc --version

# Build TB

TB_BUILD_TYPE="Release"
if [[ $TB_ENABLE_ASAN == "1" || $TB_ENABLE_UBSAN == "1" ]] ; then
  TB_BUILD_TYPE="Debug"
fi

echo "TB_BUILD_TYPE: $TB_BUILD_TYPE"
echo "TB_ENABLE_ASAN: $TB_ENABLE_ASAN"
echo "TB_ENABLE_UBSAN: $TB_ENABLE_UBSAN"

rm -rf cmakebuild
mkdir cmakebuild
cd cmakebuild

# AppImage tools (linuxdeploy and plugins) may need extract-and-run mode in
# containers where FUSE mounts are unavailable.
export APPIMAGE_EXTRACT_AND_RUN=1

# Catch2 test discovery runs test binaries during the build. Ensure a UTF-8
# locale and headless Qt platform are set for both build-time discovery and
# ctest execution.
export LANG=C.UTF-8
export LC_ALL=C.UTF-8
export QT_QPA_PLATFORM=offscreen

# On Linux, ASan also detects leaks by default. CI doesn't check for leaks. Stack use after
# return is compiled in, but only detected if enabled at runtime.
export ASAN_OPTIONS=detect_leaks=0:detect_stack_use_after_return=1

# UBSan reports errors and continues by default, so tests with undefined behavior would pass.
export UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1:suppressions=$SCRIPT_DIR/cmake/UBSanSuppressions.txt"

# Normalize ccache keys across ephemeral CI containers and checkout roots.
export CCACHE_BASEDIR="${CCACHE_BASEDIR:-$SCRIPT_DIR}"
export CCACHE_NOHASHDIR=1
export CCACHE_COMPILERCHECK=content

# install linuxdeploy into the build dir so it gets cleared with it
wget -nc https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage
wget -nc https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage
chmod u+x ./linuxdeploy-x86_64.AppImage
chmod u+x ./linuxdeploy-plugin-qt-x86_64.AppImage
./linuxdeploy-x86_64.AppImage --version
./linuxdeploy-plugin-qt-x86_64.AppImage --plugin-version

cmake .. \
  -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR" \
  -DCMAKE_BUILD_TYPE="$TB_BUILD_TYPE" \
  -DCMAKE_CXX_FLAGS="-Werror" \
  -DCMAKE_EXE_LINKER_FLAGS="-Wl,--fatal-warnings" \
  -DTB_ENABLE_CCACHE=1 \
  -DTB_ENABLE_PCH=0 \
  -DTB_ENABLE_LTO="${TB_ENABLE_LTO:-0}" \
  -DTB_ENABLE_STDLIB_HARDENING="${TB_ENABLE_STDLIB_HARDENING:-0}" \
  -DTB_ENABLE_ASAN="${TB_ENABLE_ASAN:-0}" \
  -DTB_ENABLE_UBSAN="${TB_ENABLE_UBSAN:-0}" \
  -DCMAKE_INSTALL_PREFIX=/usr \
  || exit 1

# Capped at 2 (rather than the full core count) because a handful of heavy
# third-party translation units (e.g. assimp's IFC importer) each need well
# over 2-3 GB to compile; 4-way parallel compilation reliably OOMs the
# 16 GB GitHub-hosted runner before TrenchBroom's own code is even reached.
cmake --build . --config "$TB_BUILD_TYPE" --parallel 2 || exit 1

# Run tests

BUILD_DIR=$(pwd)
ctest --test-dir "$BUILD_DIR" --output-on-failure -j || exit 1

if [[ $TB_BUILD_TYPE == "Release" ]] ; then
  cd "$BUILD_DIR"
  ldd --verbose ./app/TrenchBroom/trenchbroom

  cpack || exit 1
  ./app/TrenchBroom/generate_checksum.sh
else
  echo "Skipping packaging because this is a sanitize build"
fi
