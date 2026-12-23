# TrackDrop Roadmap

Planned medium and large features for future releases:

## 1. Private Playlists & Personal Mixes
- **Spotify OAuth (PKCE) login**: Add browser-based OAuth PKCE sign-in to unlock private playlists, Liked Songs, Discover Weekly, and Release Radar (while keeping zero-setup embed mode and Client Credentials as options).

## 2. Audio & Library Polish
- **Loudness / ReplayGain normalization**: Optional volume normalization across a playlist so tracks play at a consistent level.

## 3. More Sources & Distribution
- **Apple Music links**: Parse Apple Music song/album/playlist metadata and match to YouTube Music.
- **Multi-distribution support**: Add first-class build, dependency installer, and packaging support across popular Linux distributions (Ubuntu/Debian `.deb`, Fedora/RHEL `.rpm`, Arch/Omarchy AUR `PKGBUILD`, openSUSE) as well as universal AppImage/Flatpak bundles.
- **Automated GitHub Releases & Packaging**: GitHub Actions release workflow on `v*` tags attaching prebuilt binaries / AppImage / distro packages.
