# Spool

Paste a Spotify playlist link and save its tracks as tagged local audio files.

![Spool](docs/screenshot.png)

Spool reads public metadata from Spotify's embed page (no Spotify account or API keys), finds the closest matching recordings on YouTube Music by title, artist and duration, and downloads them with `yt-dlp` as tagged M4A, MP3 or Opus with embedded cover art.

## Requirements

- `python3`
- `yt-dlp`
- `ffmpeg`

Run `spool doctor` to check them.

## Shortcuts

| Key | Action |
| --- | --- |
| `Ctrl+L` | Focus the Spotify link |
| `Ctrl+Return` | Load the playlist |
| `Ctrl+S` | Start downloading |
| `Ctrl+O` | Choose the output folder |
| `Ctrl+E` | Open the output folder |
| `Escape` | Cancel the current job |
| `F1` / `Ctrl+?` | Show or hide the shortcuts |
| `Ctrl+Q` | Quit |

## Command line

```sh
spool doctor
spool fetch <spotify-url>
spool download <spotify-url> --out DIR [--format m4a|mp3|opus] [--limit N]
spool --help
spool --version
```

`spool <spotify-url>` also opens the window with that link prefilled.

## Notes

- Spotify's public embed page exposes up to 50 tracks per playlist; longer playlists are read up to that limit.
- Matching happens on YouTube Music, so availability and exact versions depend on what is published there. Existing files are skipped.
- Use only with music you are entitled to download.
