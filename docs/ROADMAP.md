# TrackDrop Roadmap

Planned medium and large features for future releases:

## 1. Private Playlists & Personal Mixes
- **Spotify OAuth (PKCE) login**: Add browser-based OAuth PKCE sign-in to unlock private playlists, Liked Songs, Discover Weekly, and Release Radar (while keeping zero-setup embed mode and Client Credentials as options).

## 2. Audio & Library Polish
- **Loudness / ReplayGain normalization**: Optional volume normalization across a playlist so tracks play at a consistent level.

## 3. Matching & Additional Sources
- **JioSaavn support (links + audio matching/fallback)**: Support `jiosaavn.com` song/album/playlist links directly, and use JioSaavn (320 kbps studio AAC) as a fallback or optional preferred audio source (*"Prefer JioSaavn when available"*) for Spotify and Apple Music playlists, especially Indian/film music.
- **Gaana support**: Secondary Indian/film music source alongside JioSaavn for links and fallback matching.
- **Optional Deezer (ARL) lossless source**: Optional user-supplied Deezer ARL token in Settings for ISRC-matched 320 kbps MP3 / 16-bit FLAC downloads.
- **Piped / Invidious fallback (inspired by Spotube)**: Fall back to a Piped/Invidious instance for search and audio streams when YouTube triggers bot-checks or rate limits (`429`).

## 4. Search, History & Convenience
- **Search by song or artist name**: Allow typing a plain query into the link box to search YouTube Music `#songs` directly without needing to copy a URL.
- **Recent playlists / download history**: Save a list of recently loaded playlists/albums for one-click re-opening.
- **Playlist sync mode (`--sync`)**: Remember playlist URLs per output folder to easily fetch and download only newly added tracks.
- **CLI `url` and `meta` subcommands (inspired by spotDL)**: Add `trackdrop url <link>` to resolve and print matched YouTube Music URLs without downloading, and `trackdrop meta <dir>` to re-tag or repair metadata/artwork on existing audio files.
- **Playlist metadata backup (`trackdrop save`)**: Export a playlist's tracklist and matched URLs to `.json` or `.csv` without downloading audio.
- **Batch URL / `.txt` file queue**: Paste multiple links or drop a `.txt` file of URLs to queue and process them in one session.
- **Artist link support (`open.spotify.com/artist/...`)**: Load an artist's top tracks or albums from an Artist URL.
- **Pause / Resume download queue**: Pause an active download batch between tracks and resume without losing progress.
- **Browser bookmarklet & `trackdrop://` URL handler (inspired by MeTube)**: Register `x-scheme-handler/trackdrop` so a one-click browser bookmarklet sends the active page straight into TrackDrop.
- **Scheduled playlist auto-sync (`systemd --user` timer)**: Auto-sync favorite playlists daily/weekly in the background using `--sync`.

## 5. Metadata & Reliability (inspired by Sunnify)
- **Per-track album cover art**: Fetch and embed each song's own album artwork (with playlist cover as fallback) instead of one shared playlist cover.
- **Cover art size option (`640 px` / `300 px`)**: Settings option to downscale cover art for older MP3 players and head-units.
- **Prevent sleep during downloads**: Use `systemd-inhibit` / D-Bus inhibit so long playlist downloads aren't interrupted by system suspend.
- **Folder structure templates (`{artist}/{album}/...`)**: Support subfolders in output templates for organizing a full `Artist/Album/` library tree.
- **Genre & MusicBrainz tag enrichment**: Embed `genre` when available and optionally enrich raw YouTube/SoundCloud tracks via MusicBrainz.
- **Plex / Jellyfin / Navidrome library preset (inspired by ytdl-sub)**: One-click preset for `Artist/Album (Year)/01 - Title` + `cover.jpg` + `.lrc` sidecars.
- **Diagnostic log & Copy debug info**: Write a rotating session log with a **Copy diagnostics** button in Settings/Help.
- **Automatic rate-limit backoff**: Detect HTTP `429` / rate-limit errors and retry with exponential backoff.
