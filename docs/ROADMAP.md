# TrackDrop Roadmap

Planned and potential features for future releases:

## 1. Tagging & Metadata
- **Full Spotify tags**: Embed Spotify's album name, release year, track number, and full artist list instead of relying on YouTube's video metadata.
- **Spotify cover art for Opus**: Embed Spotify cover art into `.opus` files (e.g. via `mutagen` / `METADATA_BLOCK_PICTURE`) just like `.m4a` and `.mp3`.
- **Lyrics support**: Optionally fetch and save `.lrc` synced lyrics alongside downloaded tracks.

## 2. Playlist & Link Support
- **Optional Spotify OAuth / API mode**: Keep the zero-setup public embed mode as default, with optional Spotify sign-in (PKCE) or API credentials in **Settings** to load 50+ track playlists, private playlists, and Liked Songs / Discover Weekly.
- **Short link support**: Resolve `spotify.link/...` share URLs automatically.

## 3. Matching & Recovery
- **Retry failed only**: Button to retry only tracks that ended in `error` without re-checking already saved tracks.
- **Match confidence & manual override**: Highlight `low` confidence matches in the UI, allow picking from top YouTube candidates or pasting a custom YouTube URL, and support previewing Spotify's `audioPreview` clip.
- **Track selection**: Checkboxes to include/exclude individual tracks before downloading.

## 4. Download & File Management
- **Expose existing worker flags**: Add **Overwrite existing files** (`--force`) and **Disable cover art** (`--no-art`) toggles to **Settings** and the CLI.
- **Filename templates**: Configurable output naming (e.g. `{index} - {artist} - {title}`, `{artist} - {title}`, `{title}`).
- **Playlist export**: Generate a `.m3u8` playlist file inside the downloaded playlist folder.
- **Cancel cleanup**: Remove partial `.part`, `.webp`, and `.jpg` temporary files automatically when a job is cancelled.
- **Quality & format options**: Bitrate presets (`320k`, `192k`, `128k`) and additional formats (`flac`, `ogg`).

## 5. App Polish & Persistence
- **Remember settings**: Persist `outputDir`, `format`, `matchJobs`, `downloadJobs`, `useSpotifyCover`, and `zoomFactor` across restarts via `QSettings`.
- **Drag-and-drop links**: Drop Spotify URLs directly onto the window to load them.
- **Completion notifications**: Desktop notification when a batch download finishes.
