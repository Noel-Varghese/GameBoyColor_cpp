#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.."

cmake -S . -B build/windows -DCMAKE_BUILD_TYPE=Release -DLEARNBOY_BUNDLE_SDL=ON \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/PLATFORM/Window/toolchain-mingw.cmake" "$@"
cmake --build build/windows --parallel "$(nproc)"

generators=ZIP
if command -v makensis >/dev/null 2>&1; then
  generators="ZIP;NSIS"
else
  echo "makensis not found, so no installer (Fedora: sudo dnf install mingw32-nsis, Ubuntu: sudo apt install nsis)"
fi
(cd build/windows && cpack -G "$generators" -B ../../PLATFORM/Window/dist)
rm -rf PLATFORM/Window/dist/_CPack_Packages
ls -l PLATFORM/Window/dist
