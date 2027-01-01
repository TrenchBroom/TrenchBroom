#!/bin/bash

# set -o verbose

# Check versions
qmake -v
cmake --version
ninja --version
pandoc --version

# Qt install prefix
brew --prefix qt@6

export MACOSX_DEPLOYMENT_TARGET=13.0

# Run the UI tests with real windows. They run offscreen by default.
export QT_QPA_PLATFORM=cocoa

# Build TB

echo "TB_SIGN_MAC_BUNDLE: $TB_SIGN_MAC_BUNDLE"
echo "TB_OSX_ARCHITECTURES: $TB_OSX_ARCHITECTURES"

# Note: The app bundle and the archive should be signed and notarized, otherwise macOS'
# gatekeeper will refuse to run the app. The app itself is signed as a post-build step
# using macdeployqt, and the archive is signed and notarized by the
# ./app/sign_macos_archive.sh script that is called when the build was successful. This
# script is generated from the cmake template SignMacOsBundle.cmake.in. See Build.md for
# more details on how to set up the necessary prerequisites for signing and notarizing the
# app and the archive.

rm -rf cmakebuild
mkdir cmakebuild
cd cmakebuild
cmake .. \
  -GNinja \
  -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES="$TB_OSX_ARCHITECTURES" \
  -DCMAKE_CXX_FLAGS="-Werror" \
  -DCMAKE_EXE_LINKER_FLAGS="-Wl,-fatal_warnings" \
  -DTB_ENABLE_CCACHE=1 \
  -DTB_ENABLE_PCH=0 \
  -DTB_ENABLE_LTO="${TB_ENABLE_LTO:-0}" \
  -DTB_ENABLE_STDLIB_HARDENING="${TB_ENABLE_STDLIB_HARDENING:-0}" \
  -DTB_SERIALIZE_UI_TESTS=1 \
  -DTB_RUN_MACDEPLOYQT=1 \
  -DTB_SIGN_MAC_BUNDLE=$TB_SIGN_MAC_BUNDLE \
  -DTB_SIGN_IDENTITY="$TB_SIGN_IDENTITY" \
  -DTB_NOTARIZATION_EMAIL="$TB_NOTARIZATION_EMAIL" \
  -DTB_NOTARIZATION_TEAM_ID="$TB_NOTARIZATION_TEAM_ID" \
  -DTB_NOTARIZATION_PASSWORD="$TB_NOTARIZATION_PASSWORD" \
  || exit 1

cmake --build . --config Release --parallel || exit 1

BUILD_DIR=$(pwd)
ctest --test-dir "$BUILD_DIR" --output-on-failure -j || exit 1

cd "$BUILD_DIR"

# see https://github.com/actions/runner-images/issues/7522
echo killing...; sudo pkill -9 XProtect >/dev/null || true;
echo waiting...; while pgrep XProtect; do sleep 3; done;

cpack || exit 1
./app/TrenchBroom/sign_macos_archive.sh || exit 1
./app/TrenchBroom/generate_checksum.sh || exit 1

echo "Deployment target (minos):"
otool -l ./app/TrenchBroom/TrenchBroom.app/Contents/MacOS/TrenchBroom | grep minos

echo "Shared libraries used:"
otool -L ./app/TrenchBroom/TrenchBroom.app/Contents/MacOS/TrenchBroom

echo "Binary type:"
file ./app/TrenchBroom/TrenchBroom.app/Contents/MacOS/TrenchBroom
