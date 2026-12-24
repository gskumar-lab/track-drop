# TrackDrop Roadmap

Planned medium and large features for future releases:

## 1. Private Playlists & Personal Mixes
- **Spotify OAuth (PKCE) login**: Add browser-based OAuth PKCE sign-in to unlock private playlists, Liked Songs, Discover Weekly, and Release Radar (while keeping zero-setup embed mode and Client Credentials as options).

## 2. Audio & Library Polish
- **Loudness / ReplayGain normalization**: Optional volume normalization across a playlist so tracks play at a consistent level.
- **Disc number tagging & `{disc}` filename placeholder**: Embed `disc` tags (`1/2`) and support `{disc}` in filename templates for multi-disc albums and box sets.
- **Optional leading/trailing silence trim**: Use FFmpeg `silenceremove` to strip dead air at the start or end of YouTube uploads.

## 3. Matching & Additional Sources
- **Fuzzy artist & proportion matching**: Use fuzzy string similarity (`difflib.SequenceMatcher`) and score the fraction of matched artists (`matched / total`) to handle spelling/transliteration variations.
- **Hard candidate filtering**: Reject candidates with zero title-word overlap or > 1 hour duration (full-album / loop / jukebox uploads) instead of downloading a bad fallback.
- **Quadratic duration penalty**: Scale duration mismatch penalties quadratically (`diff² / target_duration`) so 1–3s differences are forgiven while 15–40s video-song intros drop steeply.
- **ISRC search first (inspired by spotDL)**: When Spotify Web API provides a track's ISRC, search YouTube Music by ISRC first to hit the exact studio Art Track before falling back to `Artist - Title`.
- **Album mismatch penalty & main-artist weighting (inspired by spotDL)**: Downrank verified YouTube Music songs whose album differs sharply from Spotify's album (to avoid live/remix albums), weight the primary artist higher than featured artists, and support order-independent word matching (`Artist - Title` vs `Title - Artist`).
- **JioSaavn support (links + audio matching/fallback)**: Support `jiosaavn.com` song/album/playlist links directly, and use JioSaavn (320 kbps studio AAC) as a fallback or optional preferred audio source (*"Prefer JioSaavn when available"*) for Spotify and Apple Music playlists, especially Indian/film music.
- **SoundCloud fallback search (`scsearch:`)**: Fall back to SoundCloud search via `yt-dlp` when YouTube Music misses indie tracks, remixes, or mashups.
- **Gaana support**: Secondary Indian/film music source alongside JioSaavn for links and fallback matching.
- **Optional Deezer (ARL) lossless source**: Optional user-supplied Deezer ARL token in Settings for ISRC-matched 320 kbps MP3 / 16-bit FLAC downloads.
- **Piped / Invidious fallback (inspired by Spotube)**: Fall back to a Piped/Invidious instance for search and audio streams when YouTube triggers bot-checks or rate limits (`429`).

## 4. Search, History & Convenience
- **Search by song or artist name**: Allow typing a plain query into the link box to search YouTube Music `#songs` directly without needing to copy a URL.
- **Recent playlists / download history**: Save a list of recently loaded playlists/albums for one-click re-opening.
- **Embed lyrics in audio tags**: Write fetched lyrics directly into `.m4a` / `.mp3` / `.opus` metadata tags in addition to `.lrc` sidecar files.
- **Row filtering & quick selection**: Filter/hide `Already there` or `Saved` rows and add quick actions like **Select remaining** / **Select failed** for large playlists.
- **Playlist sync mode (`--sync`)**: Remember playlist URLs per output folder to easily fetch and download only newly added tracks.
- **CLI `url` and `meta` subcommands (inspired by spotDL)**: Add `trackdrop url <link>` to resolve and print matched YouTube Music URLs without downloading, and `trackdrop meta <dir>` to re-tag or repair metadata/artwork on existing audio files.
- **Playlist metadata backup (`trackdrop save`)**: Export a playlist's tracklist and matched URLs to `.json` or `.csv` without downloading audio.
- **Podcast episode detection / warning**: Detect Spotify `/episode/` and `/show/` links cleanly and warn up front instead of attempting a YouTube Music song match.
- **Batch URL / `.txt` file queue**: Paste multiple links or drop a `.txt` file of URLs to queue and process them in one session.
- **Artist link support (`open.spotify.com/artist/...`)**: Load an artist's top tracks or albums from an Artist URL.
- **Pause / Resume download queue**: Pause an active download batch between tracks and resume without losing progress.
- **Browser bookmarklet & `trackdrop://` URL handler (inspired by MeTube)**: Register `x-scheme-handler/trackdrop` so a one-click browser bookmarklet sends the active page straight into TrackDrop.
- **Scheduled playlist auto-sync (`systemd --user` timer)**: Auto-sync favorite playlists daily/weekly in the background using `--sync`.
- **Auto-open folder when done**: Optional Settings toggle to open the output folder automatically when a download finishes.

## 5. Metadata & Reliability (inspired by Sunnify)
- **Per-track album cover art**: Fetch and embed each song's own album artwork (with playlist cover as fallback) instead of one shared playlist cover.
- **ID3v2.3 & full track/album_artist tags**: Write `track` number, `album_artist`, and `-id3v2_version 3` for MP3s for maximum car stereo and legacy player compatibility.
- **Cover art size option (`640 px` / `300 px`)**: Settings option to downscale cover art for older MP3 players and head-units.
- **Prevent sleep during downloads**: Use `systemd-inhibit` / D-Bus inhibit so long playlist downloads aren't interrupted by system suspend.
- **Verified LRCLIB lyrics matching**: Verify returned LRCLIB title/artist before saving or embedding lyrics.
- **Live filename preview in Settings**: Show an example filename (e.g. `01 - Artist - Song.m4a`) below the **Filename format** selector.
- **Folder structure templates (`{artist}/{album}/...`)**: Support subfolders in output templates for organizing a full `Artist/Album/` library tree.
- **Save `cover.jpg` in album/playlist folders**: Optional toggle to write `cover.jpg` alongside embedded art for Jellyfin, Navidrome, MPD, and Foobar2000.
- **Genre & MusicBrainz tag enrichment**: Embed `genre` when available and optionally enrich raw YouTube/SoundCloud tracks via MusicBrainz.
- **Plex / Jellyfin / Navidrome library preset (inspired by ytdl-sub)**: One-click preset for `Artist/Album (Year)/01 - Title` + `cover.jpg` + `.lrc` sidecars.
- **YouTube cookies support**: Optional `--cookies` / `--cookies-from-browser` setting for age-restricted tracks or YouTube bot-check errors.
- **Proxy / SOCKS5 setting**: Optional proxy URL in Settings passed to `yt-dlp --proxy` and network requests.
- **JS runtime dependency check**: Check for `deno` / `node` / `bun` in Settings alongside `python3`, `yt-dlp`, and `ffmpeg` for reliable `yt-dlp` extraction.
- **Diagnostic log & Copy debug info**: Write a rotating session log with a **Copy diagnostics** button in Settings/Help.
- **Automatic rate-limit backoff**: Detect HTTP `429` / rate-limit errors and retry with exponential backoff.
