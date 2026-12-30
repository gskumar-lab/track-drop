# TrackDrop

**Your personal offline music & podcast saver — fast, tagged, and zero-login.**

TrackDrop is built for people who want to keep their favorite **songs, albums, artists, playlists, and podcasts** locally on Linux and Windows—with clean metadata, embedded cover art, lyrics, and original audio quality—without needing an account, browser extensions, or complicated CLI commands.

Just search by name or paste/drop a link from **Spotify**, **Apple Music / Podcasts**, **Deezer**, **JioSaavn**, **YouTube / YouTube Music**, **SoundCloud**, **Bandcamp**, or a **podcast RSS feed**, and TrackDrop handles matching, downloading, and tagging automatically.

![TrackDrop main window](docs/screenshot.png)

## Why TrackDrop?

- **Search or paste any link** — Unified search across JioSaavn, Deezer, YouTube Music, Apple Podcasts, and Spotify, plus drag-and-drop and one-click **Recent** history.
- **Original audio by default** — Keeps each source's native stream with zero re-encoding loss, or converts to `.m4a`, `.mp3`, or `.opus` with optional **`-14 LUFS` loudness normalization**.
- **Smart multi-source matching** — Automatically picks high-quality audio (including JioSaavn `320k` and phonetic/romanization search like `Ratchasan` ↔ `Ratsasan`), with a visual **Match only** & **Find matches** picker when you want control.
- **Library-ready tags & lyrics** — Embeds cover art, `.lrc` / embedded lyrics, and MusicBrainz metadata, plus a one-click **Plex / Jellyfin / Navidrome** folder preset.
- **Built for real playlists** — **Pause & Resume** anytime (even across restarts), **Finish in background** with desktop notifications, and automatic duplicate skipping.

## Download & Install

### Windows (1-Click Installer)

1. **[Download TrackDrop Installer (`trackdrop-setup-x64.exe`)](https://github.com/gskumar-lab/track-drop/releases/latest/download/trackdrop-setup-x64.exe)** *(or grab the [portable `.zip`](https://github.com/gskumar-lab/track-drop/releases/latest/download/trackdrop-windows-x64.zip) if you don't want an installer)*.
2. Double-click the downloaded file to install (no administrator password required).
3. Open **TrackDrop** from the Start Menu.
4. On first launch, if `python`, `yt-dlp`, or `ffmpeg` is missing, click **Install missing** right inside the app — TrackDrop installs them automatically.

### Linux

- **Ubuntu / Debian / Mint / Fedora**: Download the `.deb` or `.rpm` from the **[Latest Release](https://github.com/gskumar-lab/track-drop/releases/latest)** and open it with your software installer.
- **Arch / Omarchy / Any Linux (1-line terminal install)**:
  ```sh
  git clone https://github.com/gskumar-lab/track-drop.git && cd track-drop && ./bin/install
  ```
  TrackDrop will build and appear in your app launcher (or run `~/.local/bin/trackdrop`). If `python3`, `yt-dlp`, or `ffmpeg` is missing, click **Install missing** inside the app.

<details>
<summary>Manual dependency install commands (optional)</summary>

**Windows (`winget`):**
```powershell
winget install Python.Python.3.12 yt-dlp.yt-dlp Gyan.FFmpeg
```

**Arch Linux / Omarchy:**
```sh
sudo pacman -S python yt-dlp ffmpeg qt6-base qt6-declarative qt6-svg cmake
```

**Ubuntu / Debian / Linux Mint:**
```sh
sudo apt update && sudo apt install -y build-essential cmake qt6-base-dev qt6-declarative-dev qml6-module-qtquick-controls qml6-module-qtquick-layouts qml6-module-qtquick-window qml6-module-qtqml-workerscript qml6-module-qtquick-templates libqt6svg6 python3 yt-dlp ffmpeg
```

**Fedora / RHEL:**
```sh
sudo dnf install -y gcc-c++ cmake qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtsvg python3 yt-dlp ffmpeg
```

**openSUSE:**
```sh
sudo zypper install -y gcc-c++ cmake qt6-base-devel qt6-declarative-devel qt6-svg python3 yt-dlp ffmpeg
```

</details>

## How to use it

1. Open **TrackDrop**.
2. Copy a **song**, **album**, **artist**, **playlist**, or **podcast** link from **Spotify** (including `spotify.link` short links and `show`/`episode` links), **Apple Music**, **Apple Podcasts**, **Deezer**, **JioSaavn**, **YouTube**, **YouTube Music**, **SoundCloud**, **Bandcamp**, or a **direct RSS feed** — or simply type any **song, album, artist, or podcast name** to search across **JioSaavn**, **Deezer**, **YouTube Music**, **Apple Podcasts**, and **Spotify** *(when API credentials are configured)*.
3. Paste a link (using the inline **Paste** button, or **×** to clear), type a search query, or drag-and-drop any supported URL or `.csv`/`.txt`/`.json` playlist file onto the window and click **Load** / **Search** (`Ctrl+Return`). You can also click **Recent** in the top bar to re-open recently loaded links, or use the **Browser extension** (**Help → Browser extension**) to send full 100+ track playlists and **Liked Songs** straight from your browser to TrackDrop with one click.
   - TrackDrop automatically detects whether it's a **Single song**, **Album**, **Artist**, **Playlist**, **Podcast**, or **Search** query (including phonetic/romanization variants such as `Ratchasan` ↔ `Ratsasan`), and lets you refine searches inline or filter results by type (**All**, **Songs**, **Albums**, **Playlists**, **Podcasts**) and **Source** (`JioSaavn`, `Spotify`, `Deezer`, `YouTube Music`, `Apple Podcasts`). *(Spotify podcasts are resolved to the publisher's public RSS feed and downloaded directly with `Range` resume support.)*
4. Optionally filter loaded tracks (`Ctrl+F` or the filter dropdown for **Low confidence**, **Failed**, **Waiting**, **Saved**, **JioSaavn**, or **YouTube**, plus the clickable **N low confidence** header pill), uncheck tracks you don't want (or use **Remaining** / **Failed** / **Hide saved**), click **▶** to play a 30s preview (requires `ffplay` or `mpv`), or click **Match** (**Fix match** on low-confidence/failed rows) to search top JioSaavn, YouTube, and Deezer candidates (**Find matches**) or paste a custom YouTube/JioSaavn/Deezer URL.
5. Choose your **Output folder** (default: `~/Music/TrackDrop`). By default, TrackDrop keeps each source's **original audio format** without re-encoding (e.g., `.mp3` for podcast RSS, `.m4a` for JioSaavn, native Opus/M4A for YouTube). Check **Convert audio format** if you want to convert to **Format** (`m4a`, `mp3`, or `opus`) and **Quality** (`Best`, `320k`, `192k`, `128k`).
6. In the bottom footer bar, click **Match only** *(shown when tracks need matching)* to preview matches (`✓` good / `⚠` low confidence, with a matched source badge such as `JioSaavn 320k`, `YouTube Music`, or `Deezer`) without downloading, or click **Download** (`Ctrl+S`). You can **Pause** and **Resume** an active download batch at any time (even across app restarts), or close the window and choose **Finish in background** to receive a desktop notification when done. Already-matched tracks are reused automatically.
   - Playlists and albums are saved inside their own subfolder.
   - Already-downloaded files are skipped automatically (tracked by filename and `.trackdrop-index.json` URI index so changing filename templates still avoids duplicates); failed tracks are automatically retried once at the end of the batch, and you can also click **Retry failed**.

## Which format should I pick?

| Format + Quality | Best for |
| --- | --- |
| **`Original`** *(default)* | Keeps each source's native audio stream with zero re-encoding (`.mp3` for podcasts, `.m4a` for JioSaavn, native Opus/M4A for YouTube). |
| **`opus` + `Best`** | *(When **Convert audio format** is checked)* Smallest files and best quality with no re-encoding loss (Linux, Android, VLC, mpv, Foobar2000). |
| **`m4a` + `Best`** | Great all-around balance with native Apple/iOS/macOS and modern player support. |
| **`mp3` + `192k` / `320k`** | Maximum compatibility with older MP3 players and car stereos (`128k` for smaller files). |

## Settings & Dependency Check

Click **Settings** (or press `Ctrl+,`) to configure:
- **Parallel matching** & **Parallel downloading**: How many tracks are matched and downloaded concurrently.
- **Embed cover art**, **Use Spotify cover art**, & **Cover art size**: Embeds per-track or playlist square cover art (`Original`, `640 px`, or `300 px`), or falls back to the YouTube thumbnail when off.
- **Overwrite existing files**: Re-download and replace files that already exist.
- **Filename format**: `{index} - {artist} - {title}`, `{disc}-{index} - {artist} - {title}`, `{artist} - {title}`, `{title}`, `{artist}/{album}/{index} - {title}`, or `{artist}/{album} ({year})/{index} - {title}`, with a live preview.
- **Plex / Jellyfin / Navidrome preset**: One-click button in Settings to configure `Artist/Album (Year)/01 - Title` folders, embedded/folder cover art, and `.lrc` lyrics.
- **Download speed limit**: Cap download bandwidth (`Unlimited`, `500 KB/s`, `1 MB/s`, `2 MB/s`, or `5 MB/s`).
- **YouTube cookies**, **Proxy URL**, & **Piped / Invidious**: Use browser cookies (`firefox`, `chrome`, `chromium`, `brave`, `edge`), an HTTP/SOCKS5 proxy, or a custom Piped/Invidious instance URL as a fallback when YouTube rate-limits or blocks requests.
- **Trim non-music intros/outros (SponsorBlock)**, **Trim leading/trailing silence**, & **Normalize loudness (-14 LUFS)**: Strip spoken intros/outros, dead air, or normalize track volume consistently.
- **Save `cover.jpg` in album/playlist folder** & **Open output folder when done**: Extra library-folder convenience toggles.
- **Export `.m3u8` playlist**: Save a `.m3u8` playlist file in the output folder.
- **Save `.lrc` lyrics** & **Embed lyrics in audio tags**: Fetch verified `.lrc` lyrics via LRCLIB and/or embed them directly into `.m4a` / `.mp3` / `.opus` tags.
- **Enrich tags via MusicBrainz**: Optionally query MusicBrainz for missing album, release year, and genre tags.
- **Spotify Client ID / Secret** *(optional)*: Load playlists with 50+ tracks via Spotify's Web API (and enable ISRC-first matching).
- **Deezer ARL** *(optional)*: Supply a Deezer ARL token for ISRC-matched 320 kbps MP3 / FLAC downloads from Deezer.
- **Audio source** *(default: `JioSaavn (320k)`)*: Choose between `JioSaavn (320k)` and `YouTube Music` for confident matches (the other source is still used automatically as fallback).
- **Dependencies**: Live status of `python3`, `yt-dlp`, `ffmpeg`, and optional `js-runtime (deno/node)`, with **Copy log**, **Recheck**, and **Install missing** buttons.
- **Updates**: Automatic (startup) or manual GitHub release check (**Check for updates**), with one-click **Update & Restart** on Linux and release download on Windows.

All preferences are saved automatically between launches.

![TrackDrop settings popup](docs/settings.png)

## Keyboard shortcuts

| Key | Action |
| --- | --- |
| `Ctrl+L` | Focus the link / search box |
| `Ctrl+F` | Filter loaded tracks |
| `Ctrl+Return` | Load link or run search |
| `Ctrl+S` | Start downloading |
| `Ctrl+O` | Choose the output folder |
| `Ctrl+E` | Open the output folder |
| `Ctrl+,` | Open settings |
| `Ctrl++` / `Ctrl+-` | Zoom in / out (works with keypad `+` / `-` too) |
| `Ctrl+0` | Reset zoom |
| `Escape` | Close popup or cancel the current job |
| `F1` / `Ctrl+?` | Show or hide help & shortcuts |
| `Ctrl+Q` | Quit |

![TrackDrop help popup](docs/help.png)

## Terminal (CLI) usage

You can also run TrackDrop from the terminal:

```sh
trackdrop doctor
trackdrop fetch <url>
trackdrop download <url> --out DIR [--format original|m4a|mp3|opus] [--quality 0|320K|192K|128K] [--template STR] [--limit N] [--limit-rate RATE] [--jobs N] [--match-jobs N] [--no-art] [--no-spotify-cover] [--force] [--m3u8] [--lyrics] [--embed-lyrics] [--sponsorblock] [--save-cover] [--trim-silence] [--normalize] [--cover-size 0|640|300] [--musicbrainz] [--prefer-jiosaavn|--no-prefer-jiosaavn] [--deezer-arl TOKEN] [--cookies SRC] [--proxy URL] [--match-only]
trackdrop --help
trackdrop --version
```

Running `trackdrop <url>` opens the window with that link ready to load.

## Good to know

- **~100-track embed limit**: Without optional Spotify API credentials in **Settings**, Spotify's public embed page includes up to ~100 tracks per playlist (TrackDrop shows a banner with a quick **Open Settings** shortcut when a playlist hits this cap).
- **Public links only**: Private playlists and personalized mixes (like Discover Weekly) require a logged-in Spotify session and won't load here.
- **IPv4-first networking**: Network requests prefer IPv4 first (with IPv6 fallback) to avoid IPv6 stalls on dual-stack networks.
- **Terminal logs**: Launching `trackdrop` from a terminal prints live search, match, source, and download logs to `stderr`.
- Use only with music you are entitled to download.
