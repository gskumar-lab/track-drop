#!/usr/bin/env python3
"""Spool's worker: reads Spotify playlist metadata and fetches audio with yt-dlp.

Everything on stdout is one JSON object per line so the Qt app (and the CLI)
can show progress without parsing human-readable tool output. Diagnostics from
yt-dlp go to stderr.
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import unicodedata
import urllib.parse
import urllib.request

YTDLP = os.environ.get("SPOOL_YTDLP") or shutil.which("yt-dlp") or "yt-dlp"
USER_AGENT = "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 Chrome/120.0 Safari/537.36"

SPOTIFY_PATTERN = re.compile(
    r"(?:https?://open\.spotify\.com/(?:embed/)?|spotify:)(playlist|album|track)[:/]([A-Za-z0-9]+)",
    re.IGNORECASE,
)
NEXT_DATA = re.compile(r'<script id="__NEXT_DATA__"[^>]*>(.*?)</script>', re.DOTALL)
PERCENT = re.compile(r"\[download\]\s+(\d+(?:\.\d+)?)%")
BAD_WORDS = ("lyrics", "karaoke", "cover", "live at", "reaction", "tutorial", "instrumental")
ALLOWED_BAD_WORDS = ("live", "remix", "cover", "karaoke", "instrumental")


def emit(obj):
    print(json.dumps(obj, ensure_ascii=False), flush=True)


def normalize_spotify_url(url):
    """Turn a Spotify link into (kind, id, embed_url), or None."""
    match = SPOTIFY_PATTERN.search(url.strip())
    if not match:
        return None
    kind, identifier = match.group(1).lower(), match.group(2)
    return kind, identifier, f"https://open.spotify.com/embed/{kind}/{identifier}"


def clean_text(text):
    text = unicodedata.normalize("NFKD", text or "").encode("ascii", "ignore").decode("ascii")
    text = text.casefold()
    text = re.sub(r"\(feat\.[^)]*\)|\(ft\.[^)]*\)|feat\.?\s+[\w\s,&]+", " ", text)
    return re.sub(r"[^a-z0-9]+", " ", text).strip()


def sanitize_filename(text, max_length=80):
    text = re.sub(r'[<>:"/\\|?*\x00-\x1f]', " ", text or "").strip(" .")
    text = re.sub(r"\s+", " ", text)
    return (text[:max_length].rstrip(" .") or "Unknown")


def parse_embed(html, embed_url):
    match = NEXT_DATA.search(html)
    if not match:
        raise RuntimeError("Spotify's embed page did not contain playlist data")
    data = json.loads(match.group(1))
    entity = data["props"]["pageProps"]["state"]["data"]["entity"]
    cover = ""
    sources = (entity.get("coverArt") or {}).get("sources") or []
    if sources:
        cover = sources[0].get("url", "")

    entries = entity.get("trackList")
    if entries is None and entity.get("entityType") == "track":
        entries = [entity]
    entries = entries or []

    tracks = []
    for i, entry in enumerate(entries, 1):
        artist = (entry.get("subtitle") or "").replace("\xa0", " ").strip()
        tracks.append({
            "index": i,
            "title": (entry.get("title") or "").strip(),
            "artist": artist,
            "duration_ms": int(entry.get("duration") or 0),
            "uri": entry.get("uri", ""),
            "preview": (entry.get("audioPreview") or {}).get("url", ""),
        })
    return {
        "title": (entity.get("title") or entity.get("name") or "").strip(),
        "subtitle": (entity.get("subtitle") or "").strip(),
        "cover": cover,
        "type": entity.get("type", ""),
        "url": embed_url,
        "tracks": tracks,
    }


def fetch_playlist(url, html_file=None):
    parsed = normalize_spotify_url(url)
    if not parsed:
        raise ValueError("That is not a Spotify playlist, album, or track link")
    _, _, embed_url = parsed
    if html_file:
        with open(html_file, encoding="utf-8") as f:
            html = f.read()
    else:
        request = urllib.request.Request(
            embed_url, headers={"User-Agent": USER_AGENT, "Accept-Language": "en"}
        )
        with urllib.request.urlopen(request, timeout=25) as response:
            html = response.read().decode("utf-8", "replace")
    return parse_embed(html, embed_url)


def run_ytdlp(args, timeout=120):
    return subprocess.run(
        [YTDLP, "--no-warnings", "--no-playlist", *args],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        timeout=timeout,
    )


def candidate_urls(track):
    """Ask YouTube Music first, then plain YouTube as a fallback."""
    lead = track["artist"].split(",")[0].strip()
    query = f"{lead} - {track['title']}".strip(" -")
    found = []

    ytm = "https://music.youtube.com/search?q=" + urllib.parse.quote_plus(query)
    result = run_ytdlp(["--flat-playlist", "--dump-single-json", ytm], timeout=60)
    if result.returncode == 0 and result.stdout.strip():
        try:
            entries = json.loads(result.stdout).get("entries") or []
            for entry in entries:
                identifier = entry.get("id")
                if entry.get("ie_key") == "Youtube" and identifier and entry.get("url", "").find("/watch?v=") >= 0:
                    found.append("https://www.youtube.com/watch?v=" + identifier)
        except json.JSONDecodeError:
            pass

    if len(found) < 2:
        result = run_ytdlp(["--flat-playlist", "--dump-single-json", "ytsearch6:" + query], timeout=60)
        if result.returncode == 0 and result.stdout.strip():
            try:
                entries = json.loads(result.stdout).get("entries") or []
                for entry in entries:
                    identifier = entry.get("id")
                    if identifier:
                        url = "https://www.youtube.com/watch?v=" + identifier
                        if url not in found:
                            found.append(url)
            except json.JSONDecodeError:
                pass
    return query, found[:6]


def score_candidate(track, candidate):
    """Score a YouTube result against Spotify's title, artist and duration."""
    title = clean_text(track["title"])
    artist = clean_text(track["artist"].split(",")[0])
    cand_title = clean_text(candidate.get("title") or "")
    cand_channel = clean_text(candidate.get("channel") or "")
    description = (candidate.get("description") or "").lower()

    t_tokens = set(title.split())
    c_tokens = set(cand_title.split())
    overlap = len(t_tokens & c_tokens) / max(1, len(t_tokens))

    bad = any(word in cand_title for word in BAD_WORDS) and not any(
        word in title for word in ALLOWED_BAD_WORDS
    )
    official = "topic" in cand_channel or "provided to youtube" in description

    score = 60 * overlap
    if title and title in cand_title:
        score += 25
    if artist and (artist in cand_title or artist in cand_channel):
        score += 20
    if official:
        score += 12
    if bad:
        score -= 70

    target = track["duration_ms"] / 1000.0
    duration = candidate.get("duration") or 0
    diff = abs(duration - target) if duration else 999
    score -= min(80, diff * 3.5)
    if diff > 12:
        score -= 40
    return score, diff


def fetch_candidate_metadata(urls):
    if not urls:
        return []
    result = run_ytdlp(["--skip-download", "--dump-json", "--ignore-errors", *urls], timeout=180)
    candidates = []
    for line in result.stdout.splitlines():
        line = line.strip()
        if not line.startswith("{"):
            continue
        try:
            data = json.loads(line)
            if data.get("_type") == "video" or data.get("duration") is not None:
                candidates.append(data)
        except json.JSONDecodeError:
            continue
    return candidates


def download_track(track, match, out_dir, audio_format, embed_art=True, force=False):
    lead = track["artist"].split(",")[0].strip() or "Unknown"
    stem = f"{track['index']:02d} - {sanitize_filename(lead)} - {sanitize_filename(track['title'])}"
    final = os.path.join(out_dir, stem + "." + audio_format)
    if os.path.exists(final) and not force:
        return "skipped", final, ""

    outtmpl = os.path.join(out_dir, stem + ".%(ext)s")
    base_args = [
        "--retries", "2", "--fragment-retries", "2",
        "-x", "--audio-format", audio_format, "--audio-quality", "0",
        "--add-metadata", "--newline",
    ]
    if embed_art:
        base_args += ["--embed-thumbnail", "--convert-thumbnails", "jpg"]

    # YouTube sometimes refuses the first player client with a 403; try the
    # others before giving up on a well-matched video.
    clients = (None, "web_safari", "tv_embedded", "android_vr")
    last_error = ""
    for client in clients:
        args = list(base_args)
        if client:
            args += ["--extractor-args", "youtube:player_client=" + client]
        args += ["-o", outtmpl, match["url"]]
        process = subprocess.Popen(
            [YTDLP, "--no-warnings", "--no-playlist", *args],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        last_error, percent = "", 0
        for line in process.stdout:
            line = line.rstrip()
            if line.startswith("ERROR:"):
                last_error = line
            p = PERCENT.search(line)
            if p:
                value = int(float(p.group(1)))
                if value >= percent + 10:
                    percent = value
                    emit({"type": "progress", "index": track["index"], "percent": value})
        process.wait()
        if process.returncode == 0:
            break
    else:
        return "error", "", last_error or f"yt-dlp exited with status {process.returncode}"

    if not os.path.exists(final):
        found = [
            os.path.join(out_dir, name) for name in os.listdir(out_dir)
            if name.startswith(stem + ".") and not name.endswith((".webp", ".jpg", ".part"))
        ]
        if found:
            final = found[0]
        else:
            return "error", "", "Download finished but no audio file was written"
    return "done", final, ""


def ranked_matches(track, candidates):
    scored = []
    for candidate in candidates:
        score, diff = score_candidate(track, candidate)
        scored.append((score, {
            "id": candidate.get("id", ""),
            "title": candidate.get("title", ""),
            "channel": candidate.get("channel", ""),
            "duration": candidate.get("duration") or 0,
            "url": "https://www.youtube.com/watch?v=" + candidate.get("id", ""),
            "score": round(score, 1),
            "diff": round(diff, 1),
            "confidence": "low" if diff > 12 or score < 55 else "good",
        }))
    scored.sort(key=lambda item: item[0], reverse=True)
    return [match for _, match in scored]


def download_all(tracks_path, out_dir, audio_format, limit=0, embed_art=True, force=False):
    with open(tracks_path, encoding="utf-8") as f:
        data = json.load(f)
    tracks = data["tracks"] if isinstance(data, dict) else data
    if limit > 0:
        tracks = tracks[:limit]
    os.makedirs(out_dir, exist_ok=True)

    counts = {"done": 0, "skipped": 0, "error": 0}
    for track in tracks:
        index = track["index"]
        emit({"type": "track", "index": index, "status": "searching"})
        try:
            query, urls = candidate_urls(track)
            candidates = fetch_candidate_metadata(urls)
            matches = ranked_matches(track, candidates)
        except Exception as exc:
            emit({"type": "track", "index": index, "status": "error", "error": str(exc)})
            counts["error"] += 1
            continue
        if not matches:
            emit({"type": "track", "index": index, "status": "error",
                  "error": f"No YouTube match for {query}"})
            counts["error"] += 1
            continue
        match = matches[0]
        emit({"type": "track", "index": index, "status": "matched", "match": match})
        emit({"type": "track", "index": index, "status": "downloading"})
        error, status, filename = "", "error", ""
        for attempt in matches[:3]:
            if attempt is not match:
                emit({"type": "track", "index": index, "status": "matched", "match": attempt})
            try:
                status, filename, error = download_track(
                    track, attempt, out_dir, audio_format, embed_art, force
                )
            except Exception as exc:
                status, filename, error = "error", "", str(exc)
            if status in ("done", "skipped"):
                match = attempt
                break
        counts[status] += 1
        emit({
            "type": "track", "index": index, "status": status,
            "file": filename, "error": error, "match": match,
        })
    emit({"type": "done", **counts})


def selftest():
    assert normalize_spotify_url("https://open.spotify.com/playlist/37i9dQZF1DXcBWIGoYBM5M?si=abc")[2] \
        == "https://open.spotify.com/embed/playlist/37i9dQZF1DXcBWIGoYBM5M"
    assert normalize_spotify_url("spotify:track:3zOYmiNOuyDL0ClxJcEJ0T")[0] == "track"
    assert normalize_spotify_url("https://example.com/song") is None
    assert clean_text("Stop The Wedding! (feat. Someone)") == "stop the wedding"
    assert sanitize_filename("A/B: C?") == "A B C"

    track = {"title": "Stop The Wedding!", "artist": "Ashe", "duration_ms": 198840}
    official = {"title": "Stop The Wedding!", "channel": "Ashe - Topic", "duration": 199,
                "description": "Provided to YouTube by Atlantic Records"}
    lyrics = {"title": "Ashe - Stop The Wedding! (Lyrics)", "channel": "WaveMusic", "duration": 200}
    live = {"title": "Ashe: Stop The Wedding! | The Tonight Show", "channel": "Fallon", "duration": 244}
    assert score_candidate(track, official)[0] > score_candidate(track, lyrics)[0]
    assert score_candidate(track, official)[0] > score_candidate(track, live)[0]
    assert ranked_matches(track, [live, lyrics, official])[0]["confidence"] == "good"
    assert ranked_matches(track, [live])[0]["confidence"] == "low"
    print("selftest ok")


def main():
    parser = argparse.ArgumentParser(description="Spool worker")
    sub = parser.add_subparsers(dest="command", required=True)

    fetch = sub.add_parser("fetch")
    fetch.add_argument("url")
    fetch.add_argument("--html", help="Read embed HTML from a file (offline tests)")

    download = sub.add_parser("download")
    download.add_argument("--tracks", required=True)
    download.add_argument("--out", required=True)
    download.add_argument("--format", default="m4a", choices=("m4a", "mp3", "opus"))
    download.add_argument("--limit", type=int, default=0)
    download.add_argument("--no-art", action="store_true")
    download.add_argument("--force", action="store_true")

    sub.add_parser("selftest")

    args = parser.parse_args()
    try:
        if args.command == "fetch":
            emit(fetch_playlist(args.url, args.html))
        elif args.command == "download":
            download_all(args.tracks, args.out, args.format, args.limit,
                         embed_art=not args.no_art, force=args.force)
        elif args.command == "selftest":
            selftest()
    except Exception as exc:
        emit({"type": "error", "error": str(exc)})
        sys.exit(1)


if __name__ == "__main__":
    main()
