# TrackDrop Roadmap

Planned medium and large features for future releases:

## 1. Private Playlists & Personal Mixes
- **Spotify OAuth (PKCE) login**: Add browser-based OAuth PKCE sign-in to unlock private playlists, Liked Songs, Discover Weekly, and Release Radar (while keeping zero-setup embed mode and Client Credentials as options).
- **Bookmarklet large-playlist completeness**: Improve Spotify Web Player virtual-scroll handling (longer settle wait for lazy-loaded chunks, `aria-rowindex` tracking, and duplicate/local-row handling) so large playlists export all tracks reliably.
- **Full Spotify playlist import (replacing bookmarklet)**: Evaluate a cleaner replacement for the manual bookmarklet + JSON workflow — either an in-app Spotify web sheet, a one-click browser extension posting to a local TrackDrop endpoint, or direct anonymous Web Player API fetching.

## 2. Matching & Additional Sources
- **Gaana support**: Secondary Indian/film music source alongside JioSaavn for links and fallback matching.

## 3. Search, History & Convenience
- **Playlist sync mode (`--sync`)**: Remember playlist URLs per output folder to easily fetch and download only newly added tracks.
- **CLI `url` and `meta` subcommands (inspired by spotDL)**: Add `trackdrop url <link>` to resolve and print matched YouTube Music URLs without downloading, and `trackdrop meta <dir>` to re-tag or repair metadata/artwork on existing audio files.
- **Playlist metadata backup (`trackdrop save`)**: Export a playlist's tracklist and matched URLs to `.json` or `.csv` without downloading audio.
- **Batch URL / `.txt` file queue**: Paste multiple links or drop a `.txt` file of URLs to queue and process them in one session.
- **Scheduled playlist auto-sync (`systemd --user` timer)**: Auto-sync favorite playlists daily/weekly in the background using `--sync`.

## 4. Updates & Maintenance
- **Automatic / Manual update checker & updater**: Check GitHub releases (`vX.Y.Z`) manually from Settings (or optionally on startup) and pull, rebuild, and reinstall TrackDrop in-place with one click.
