#!/bin/bash
set -euo pipefail

# Build a .deb package for Ubuntu, Debian, and Linux Mint.
root="$(cd "$(dirname "$0")/../.." && pwd)"
version="${1:-0.5.0}"
arch="$(dpkg --print-architecture)"
out_dir="${2:-$root/dist}"
stage="$root/build-deb/trackdrop_${version}_${arch}"

rm -rf "$root/build-deb"
cmake -B "$root/build-deb/cmake" -S "$root" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build "$root/build-deb/cmake" -j"$(nproc)"
DESTDIR="$stage" cmake --install "$root/build-deb/cmake"

mkdir -p "$stage/DEBIAN" "$out_dir"
cat > "$stage/DEBIAN/control" <<EOF
Package: trackdrop
Version: $version
Section: sound
Priority: optional
Architecture: $arch
Maintainer: gskumar-lab <https://github.com/gskumar-lab/track-drop>
Depends: libc6, libstdc++6, libqt6core6 | libqt6core6t64, libqt6gui6 | libqt6gui6t64, libqt6network6 | libqt6network6t64, libqt6qml6, libqt6quick6, libqt6quickcontrols2-6, libqt6dbus6 | libqt6dbus6t64, qml6-module-qtquick-controls, qml6-module-qtquick-layouts, qml6-module-qtquick-window, qml6-module-qtqml-workerscript, qml6-module-qtquick-templates, python3, ffmpeg
Recommends: yt-dlp
Description: Save songs, albums, and playlists as tagged audio
 Paste or drop any Spotify, Apple Music, YouTube, SoundCloud, or Bandcamp
 song, album, or playlist link and save the music as tagged m4a, mp3, or opus.
EOF

dpkg-deb --build --root-owner-group "$stage" "$out_dir/trackdrop_${version}_${arch}.deb"
echo "Built $out_dir/trackdrop_${version}_${arch}.deb"
