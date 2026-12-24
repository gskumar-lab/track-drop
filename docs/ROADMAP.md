# TrackDrop Roadmap

Planned medium and large features for future releases:

## 1. Private Playlists & Personal Mixes
- **Spotify OAuth (PKCE) login**: Add browser-based OAuth PKCE sign-in to unlock private playlists, Liked Songs, Discover Weekly, and Release Radar (while keeping zero-setup embed mode and Client Credentials as options).

## 2. Audio & Library Polish
- **Loudness / ReplayGain normalization**: Optional volume normalization across a playlist so tracks play at a consistent level.

## 3. Matching & Additional Sources
- **Fuzzy artist & proportion matching**: Use fuzzy string similarity (`difflib.SequenceMatcher`) and score the fraction of matched artists (`matched / total`) to handle spelling/transliteration variations.
- **Hard candidate filtering**: Reject candidates with zero title-word overlap or > 1 hour duration (full-album / loop / jukebox uploads) instead of downloading a bad fallback.
- **Quadratic duration penalty**: Scale duration mismatch penalties quadratically (`diff² / target_duration`) so 1–3s differences are forgiven while 15–40s video-song intros drop steeply.
- **JioSaavn link support**: Add JioSaavn song, album, and playlist support (great for Bollywood / Indian film music).

## 4. Search, History & Convenience
- **Search by song or artist name**: Allow typing a plain query into the link box to search YouTube Music `#songs` directly without needing to copy a URL.
- **Recent playlists / download history**: Save a list of recently loaded playlists/albums for one-click re-opening.
- **Embed lyrics in audio tags**: Write fetched lyrics directly into `.m4a` / `.mp3` / `.opus` metadata tags in addition to `.lrc` sidecar files.
- **Row filtering & quick selection**: Filter/hide `Already there` or `Saved` rows and add quick actions like **Select remaining** / **Select failed** for large playlists.
- **Playlist sync mode (`--sync`)**: Remember playlist URLs per output folder to easily fetch and download only newly added tracks.
- **Auto-open folder when done**: Optional Settings toggle to open the output folder automatically when a download finishes.
