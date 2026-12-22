# TrackDrop

Paste a public Spotify song, album, or playlist link and save the tracks to your computer as tagged `.m4a`, `.mp3`, or `.opus` audio files — no Spotify account or API keys needed.

![TrackDrop main window](docs/screenshot.png)

## How it works

1. You paste a public Spotify link (single song, album, or playlist).
2. TrackDrop reads the track list from Spotify's public embed page.
3. For each track, it finds the best matching recording on YouTube Music (or YouTube) by title, artist, and duration.
4. Matching and downloading run in parallel, and each file is saved with metadata and cover art into a folder named after the playlist/album (or directly into your chosen folder for a single song).

## Quick start (for beginners)

### 1. Install what you need

TrackDrop needs three small tools on your computer:
- `python3`
- `yt-dlp`
- `ffmpeg`

**On Arch Linux / Omarchy:**
```sh
sudo pacman -S python yt-dlp ffmpeg
```

**On Ubuntu / Debian:**
```sh
sudo apt install python3 ffmpeg
pip3 install --user yt-dlp
```

> **Tip:** If you open TrackDrop and any of those are missing, a banner will show up right inside the app with an **Install missing** button.

### 2. Build and run TrackDrop

From inside this project folder:

```sh
./bin/build
./build/trackdrop
```

To install it into your user app launcher (`~/.local`):
```sh
cmake --install build --prefix ~/.local
```

### 3. Download your music

1. Copy a public **song**, **album**, or **playlist** link from Spotify.
2. Paste it into the top bar and click **Load** (or press `Ctrl+Return`).
   - TrackDrop automatically detects whether it's a **Single song**, **Album**, or **Playlist**.
3. Pick your **Output folder** (defaults to `~/Music/TrackDrop`) and audio **Format** (`m4a`, `mp3`, or `opus`).
4. Click **Download** (`Ctrl+S`).
   - Playlists and albums are saved inside a new subfolder named after the playlist/album.
   - Already-downloaded files are automatically skipped.

## Settings & Dependency Check

Click **Settings** (or press `Ctrl+,`) to configure:
- **Parallel matching**: How many tracks are searched on YouTube at the same time.
- **Parallel downloading**: How many matched tracks download at the same time.
- **Use Spotify cover art**: Embeds Spotify's square album/playlist cover art when available (for `m4a`/`mp3`), or falls back to the YouTube thumbnail when off.
- **Dependencies**: Live status of `python3`, `yt-dlp`, and `ffmpeg`, with **Recheck** and **Install missing** buttons.

![TrackDrop settings popup](docs/settings.png)

## Keyboard shortcuts

| Key | Action |
| --- | --- |
| `Ctrl+L` | Focus the Spotify link box |
| `Ctrl+Return` | Load the link |
| `Ctrl+S` | Start downloading |
| `Ctrl+O` | Choose the output folder |
| `Ctrl+E` | Open the output folder |
| `Ctrl+,` | Open settings |
| `Ctrl++` / `Ctrl+-` | Zoom in / out (works with keypad `+` / `-` too) |
| `Ctrl+0` | Reset zoom |
| `Escape` | Close popup or cancel the current job |
| `F1` / `Ctrl+?` | Show or hide shortcuts |
| `Ctrl+Q` | Quit |

## Command line usage

You can also use TrackDrop from the terminal without opening a window:

```sh
trackdrop doctor
trackdrop fetch <spotify-url>
trackdrop download <spotify-url> --out DIR [--format m4a|mp3|opus] [--limit N] [--jobs N] [--match-jobs N] [--no-spotify-cover]
trackdrop --help
trackdrop --version
```

Running `trackdrop <spotify-url>` opens the window with that link already filled in.

## Good to know

- **50-track limit**: Spotify's public embed page only exposes up to 50 tracks per playlist.
- **Public links only**: Private playlists and personalized mixes (like Discover Weekly) require a logged-in Spotify session and won't load here.
- **Matching**: Songs are matched on YouTube Music / YouTube, so availability depends on what is published there.
- Use only with music you are entitled to download.
