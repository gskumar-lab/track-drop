# TrackDrop

Paste any public Spotify song, album, or playlist link and save the music to your computer as `.m4a`, `.mp3`, or `.opus` files — no Spotify login or API keys needed.

![TrackDrop main window](docs/screenshot.png)

## One-step install

Open your terminal, copy-paste this single command, and press **Enter**:

```sh
git clone https://github.com/gskumar-lab/track-drop.git && cd track-drop && ./bin/install
```

That's it! TrackDrop will build and appear in your app launcher (or run `~/.local/bin/trackdrop`).

> **First time?** TrackDrop needs `python3`, `yt-dlp`, and `ffmpeg` to download audio. If any of them are missing when you open the app, just click **Install missing** right inside the window (or in **Settings**).

<details>
<summary>Manual dependency install commands (optional)</summary>

**Arch Linux / Omarchy:**
```sh
sudo pacman -S python yt-dlp ffmpeg qt6-base qt6-declarative qt6-svg cmake
```

**Ubuntu / Debian:**
```sh
sudo apt install python3 ffmpeg qt6-base-dev qt6-declarative-dev libqt6svg6 cmake
pip3 install --user yt-dlp
```

</details>

## How to use it

1. Open **TrackDrop**.
2. Copy a public **song**, **album**, or **playlist** link from Spotify.
3. Paste it into the top box and click **Load** (or press `Ctrl+Return`).
   - TrackDrop automatically detects whether it's a **Single song**, **Album**, or **Playlist**.
4. Choose your **Output folder** (default: `~/Music/TrackDrop`) and **Format** (`m4a`, `mp3`, or `opus`).
5. Click **Download** (`Ctrl+S`).
   - Playlists and albums are saved inside their own subfolder.
   - Songs you already downloaded are skipped automatically.

## Settings & Dependency Check

Click **Settings** (or press `Ctrl+,`) to adjust:
- **Parallel matching**: How many songs are searched on YouTube at once.
- **Parallel downloading**: How many matched songs download at once.
- **Use Spotify cover art**: Embeds Spotify's square cover art when available (`m4a`/`mp3`), or uses the YouTube thumbnail when off.
- **Dependencies**: Shows whether `python3`, `yt-dlp`, and `ffmpeg` are installed, with **Recheck** and **Install missing** buttons.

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

## Terminal (CLI) usage

You can also run TrackDrop from the terminal:

```sh
trackdrop doctor
trackdrop fetch <spotify-url>
trackdrop download <spotify-url> --out DIR [--format m4a|mp3|opus] [--limit N] [--jobs N] [--match-jobs N] [--no-spotify-cover]
trackdrop --help
trackdrop --version
```

Running `trackdrop <spotify-url>` opens the window with that link ready to load.

## Good to know

- **50-track limit**: Spotify's public link preview only includes up to 50 tracks per playlist.
- **Public links only**: Private playlists and personalized mixes (like Discover Weekly) require a logged-in Spotify session and won't load here.
- **YouTube matching**: Songs are matched on YouTube Music / YouTube, so availability depends on what is published there.
- Use only with music you are entitled to download.
