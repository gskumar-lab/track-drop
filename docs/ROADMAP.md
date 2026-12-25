# TrackDrop Roadmap

Planned medium and large features for future releases:

## 1. Private Playlists & Personal Mixes
- **Spotify OAuth (PKCE) login**: Add browser-based OAuth PKCE sign-in to unlock private playlists, Liked Songs, Discover Weekly, and Release Radar (while keeping zero-setup embed mode and Client Credentials as options).

## 2. Audio & Library Polish
- **Loudness / ReplayGain normalization**: Optional volume normalization across a playlist so tracks play at a consistent level.

## 3. Matching & Additional Sources
- **Gaana support**: Secondary Indian/film music source alongside JioSaavn for links and fallback matching.
- **Piped / Invidious fallback (inspired by Spotube)**: Fall back to a Piped/Invidious instance for search and audio streams when YouTube triggers bot-checks or rate limits (`429`).

## 4. Search, History & Convenience
- **Recent playlists / download history**: Save a list of recently loaded playlists/albums for one-click re-opening.
- **Playlist sync mode (`--sync`)**: Remember playlist URLs per output folder to easily fetch and download only newly added tracks.
- **CLI `url` and `meta` subcommands (inspired by spotDL)**: Add `trackdrop url <link>` to resolve and print matched YouTube Music URLs without downloading, and `trackdrop meta <dir>` to re-tag or repair metadata/artwork on existing audio files.
- **Playlist metadata backup (`trackdrop save`)**: Export a playlist's tracklist and matched URLs to `.json` or `.csv` without downloading audio.
- **Batch URL / `.txt` file queue**: Paste multiple links or drop a `.txt` file of URLs to queue and process them in one session.
- **Artist link support (`open.spotify.com/artist/...`)**: Load an artist's top tracks or albums from an Artist URL.
- **Pause / Resume download queue**: Pause an active download batch between tracks and resume without losing progress.
- **Browser bookmarklet & `trackdrop://` URL handler (inspired by MeTube)**: Register `x-scheme-handler/trackdrop` so a one-click browser bookmarklet sends the active page straight into TrackDrop.
- **Scheduled playlist auto-sync (`systemd --user` timer)**: Auto-sync favorite playlists daily/weekly in the background using `--sync`.
