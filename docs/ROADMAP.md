# TrackDrop Roadmap

All **v0.2.0** roadmap items have been completed. Planned and potential features for future releases:

## 1. Private Playlists & Personal Mixes
- **Spotify OAuth (PKCE) login**: Add browser-based OAuth PKCE sign-in to unlock private playlists, Liked Songs, Discover Weekly, and Release Radar (while keeping zero-setup embed mode and Client Credentials as options).

## 2. Smarter Matching & In-App Preview
- **Play audio preview**: Add a play button on each track row to preview Spotify's 30s `audioPreview` clip before downloading.
- **Candidate picker**: Let users click a track (especially `low` confidence matches) to choose from the top 4 YouTube results with duration and channel details.
- **SponsorBlock music-offtopic trimming**: Optional `yt-dlp --sponsorblock-remove music_offtopic` toggle to trim spoken intros/outros from music videos.

## 3. Audio & Library Polish
- **Loudness / ReplayGain normalization**: Optional volume normalization across a playlist so tracks play at a consistent level.
- **Duplicate detection by Spotify URI**: Track downloaded Spotify track IDs so re-downloading with a different filename template still skips already-saved songs.
- **Download speed limit**: Optional `yt-dlp --limit-rate` setting to cap bandwidth usage on large playlists.

## 4. More Sources & Distribution
- **Additional sources**: Support **Apple Music** links (metadata matched to YouTube Music) and **SoundCloud** / **Bandcamp** links (direct via `yt-dlp`).
- **Multi-distribution support**: Add first-class build, dependency installer, and packaging support across popular Linux distributions (Ubuntu/Debian `.deb`, Fedora/RHEL `.rpm`, Arch/Omarchy AUR `PKGBUILD`, openSUSE) as well as universal AppImage/Flatpak bundles.
- **Automated GitHub Releases & Packaging**: GitHub Actions release workflow on `v*` tags attaching prebuilt binaries / AppImage / distro packages.
