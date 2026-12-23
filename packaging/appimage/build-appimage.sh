#!/bin/bash
set -euo pipefail

# Build a portable AppImage using linuxdeploy + linuxdeploy-plugin-qt (or appimagetool).
root="$(cd "$(dirname "$0")/../.." && pwd)"
version="${1:-0.4.0}"
out_dir="${2:-$root/dist}"
appdir="$root/build-appimage/TrackDrop.AppDir"

rm -rf "$root/build-appimage"
mkdir -p "$appdir" "$out_dir"
cmake -B "$root/build-appimage/cmake" -S "$root" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build "$root/build-appimage/cmake" -j"$(nproc)"
DESTDIR="$appdir" cmake --install "$root/build-appimage/cmake"

if command -v linuxdeploy >/dev/null 2>&1; then
  export QMAKE="${QMAKE:-qmake6}"
  export EXTRA_QT_MODULES="svg"
  linuxdeploy --appdir "$appdir" --plugin qt --output appimage
  mv TrackDrop*.AppImage "$out_dir/TrackDrop-${version}-x86_64.AppImage"
  echo "Built $out_dir/TrackDrop-${version}-x86_64.AppImage"
else
  echo "linuxdeploy not found; staged AppDir at $appdir"
fi
