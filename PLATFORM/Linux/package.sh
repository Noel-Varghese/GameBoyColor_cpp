#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.."

cmake -S . -B build/linux-package -DCMAKE_BUILD_TYPE=Release -DLEARNBOY_BUNDLE_SDL=ON \
  -DCMAKE_INSTALL_PREFIX=/usr "-DCMAKE_EXE_LINKER_FLAGS=-static-libstdc++ -static-libgcc" "$@"
cmake --build build/linux-package --parallel "$(nproc)"

generators=DEB
if command -v rpmbuild >/dev/null 2>&1; then
  generators="DEB;RPM"
else
  echo "rpmbuild not found, so no .rpm (Fedora: sudo dnf install rpm-build, Ubuntu: sudo apt install rpm)"
fi
(cd build/linux-package && cpack -G "$generators" -B ../../PLATFORM/Linux/dist)
rm -rf PLATFORM/Linux/dist/_CPack_Packages
ls -l PLATFORM/Linux/dist
