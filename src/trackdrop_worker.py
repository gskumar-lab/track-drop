#!/usr/bin/env python3
"""TrackDrop's worker: reads Spotify playlist metadata and fetches audio with yt-dlp.

Everything on stdout is one JSON object per line so the Qt app (and the CLI)
can show progress without parsing human-readable tool output. Diagnostics from
yt-dlp go to stderr.
"""

import argparse
import base64
import concurrent.futures
import csv
import difflib
import hashlib
import html
import json
import os
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile

if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if hasattr(sys.stderr, "reconfigure"):
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")
import threading
import time
import unicodedata
import urllib.parse
import urllib.request
import xml.etree.ElementTree as ET
from email.utils import parsedate_to_datetime

YTDLP = os.environ.get("TRACKDROP_YTDLP") or shutil.which("yt-dlp") or "yt-dlp"
USER_AGENT = "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 Chrome/120.0 Safari/537.36"
_WIN_NO_WINDOW = getattr(subprocess, "CREATE_NO_WINDOW", 0)
_REAL_GETADDRINFO = socket.getaddrinfo
_ADDRINFO_TLS = threading.local()


def _scoped_getaddrinfo(host, port, family=0, type=0, proto=0, flags=0):
    if getattr(_ADDRINFO_TLS, "ipv4_only", False):
        return _REAL_GETADDRINFO(host, port, socket.AF_INET, type, proto, flags)
    return _REAL_GETADDRINFO(host, port, family, type, proto, flags)


socket.getaddrinfo = _scoped_getaddrinfo

SHORT_SPOTIFY_PATTERN = re.compile(
    r"https?://spotify\.link/[A-Za-z0-9]+",
    re.IGNORECASE,
)
SPOTIFY_PATTERN = re.compile(
    r"(?:https?://open\.spotify\.com/(?:embed/)?(?:intl-[a-z-]+/)?|spotify:)(playlist|album|track|artist)[:/]([A-Za-z0-9]+)",
    re.IGNORECASE,
)
PODCAST_PATTERN = re.compile(
    r"(?:https?://open\.spotify\.com/(?:embed/)?(?:intl-[a-z-]+/)?|spotify:)(episode|show)[:/]([A-Za-z0-9]+)",
    re.IGNORECASE,
)
APPLE_PODCAST_PATTERN = re.compile(
    r"^https?://podcasts\.apple\.com/(?:[a-z]{2}/)?podcast/(?:[^/]+/)?id(\d+)",
    re.IGNORECASE,
)
RSS_URL_PATTERN = re.compile(
    r"^https?://[^\s]+(?:\.rss|\.xml|/rss|/feed)(?:[/?#].*)?$",
    re.IGNORECASE,
)
YOUTUBE_PATTERN = re.compile(
    r"^https?://(?:(?:www|m|music)\.)?(?:youtube\.com|youtu\.be)/",
    re.IGNORECASE,
)
SOUNDCLOUD_PATTERN = re.compile(
    r"^https?://(?:(?:www|m|on)\.)?soundcloud\.com/\S+",
    re.IGNORECASE,
)
BANDCAMP_PATTERN = re.compile(
    r"^https?://[A-Za-z0-9-]+\.bandcamp\.com/(?:album|track)/\S+",
    re.IGNORECASE,
)
APPLE_MUSIC_PATTERN = re.compile(
    r"^https?://music\.apple\.com/(?:[a-z]{2}/)?(album|playlist|song)/[^\s]+",
    re.IGNORECASE,
)
JIOSAAVN_PATTERN = re.compile(
    r"^https?://(?:www\.)?jiosaavn\.com/(song|album|featured|s/playlist)/[^\s?#]+/([A-Za-z0-9_,-]+)",
    re.IGNORECASE,
)
DEEZER_PATTERN = re.compile(
    r"^https?://(?:www\.)?deezer\.com/(?:[a-z]{2}/)?(track|album|playlist|artist)/(\d+)",
    re.IGNORECASE,
)
APPLE_SERIALIZED_DATA = re.compile(
    r'<script[^>]+id=["\']serialized-server-data["\'][^>]*>(.*?)</script>', re.DOTALL
)
APPLE_LD_JSON = re.compile(
    r'<script[^>]+type=["\']application/ld\+json["\'][^>]*>(.*?)</script>', re.DOTALL
)
NEXT_DATA = re.compile(r'<script id="__NEXT_DATA__"[^>]*>(.*?)</script>', re.DOTALL)
PERCENT = re.compile(r"\[download\]\s+(\d+(?:\.\d+)?)%")
BAD_WORDS = (
    "lyrics", "karaoke", "cover", "live", "live at", "concert", "tour", "unplugged",
    "acoustic", "reprise", "lofi", "lo fi", "reaction", "tutorial", "instrumental",
    "official video", "music video", "visualizer", "slowed", "sped up", "nightcore",
    "8d audio", "8d", "3d audio", "3d", "spatial audio", "bass boosted", "megamix",
    "mashup", "remix", "extended", "club mix", "radio edit", "dj mix",
    "full video", "video song", "jukebox", "promo", "teaser", "trailer",
)
ALLOWED_BAD_WORDS = (
    "live", "remix", "cover", "karaoke", "instrumental", "acoustic", "unplugged",
    "reprise", "lofi", "lo fi", "slowed", "sped up", "nightcore", "mashup",
    "extended", "club mix", "radio edit", "dj mix", "8d", "3d",
)
BAD_WORD_PATTERNS = tuple(re.compile(rf"\b{re.escape(w)}\b") for w in BAD_WORDS)
ALLOWED_WORD_PATTERNS = tuple(re.compile(rf"\b{re.escape(w)}\b") for w in ALLOWED_BAD_WORDS)
LANGUAGE_MARKERS = (
    "tamil", "telugu", "hindi", "malayalam", "kannada", "punjabi",
    "bengali", "marathi", "gujarati", "english", "spanish", "japanese", "korean",
)
LANGUAGE_PATTERNS = {lang: re.compile(rf"\b{lang}\b") for lang in LANGUAGE_MARKERS}


_emit_lock = threading.Lock()
_index_lock = threading.Lock()
INDEX_FILENAME = ".trackdrop-index.json"


def load_uri_index(out_dir):
    path = os.path.join(out_dir, INDEX_FILENAME)
    try:
        with open(path, encoding="utf-8") as f:
            data = json.load(f)
        return data if isinstance(data, dict) else {}
    except Exception:
        return {}


def save_uri_index(out_dir, index_map):
    if not index_map:
        return
    path = os.path.join(out_dir, INDEX_FILENAME)
    with _index_lock:
        tmp_path = path + ".tmp"
        try:
            with open(tmp_path, "w", encoding="utf-8") as f:
                json.dump(index_map, f, ensure_ascii=False, indent=2)
            os.replace(tmp_path, path)
        except Exception:
            if os.path.exists(tmp_path):
                try:
                    os.remove(tmp_path)
                except OSError:
                    pass


def find_indexed_file(out_dir, track, uri_index):
    uri = (track.get("uri") or "").strip()
    if not uri:
        return None
    rel = uri_index.get(uri)
    if not rel:
        return None
    candidate = os.path.join(out_dir, rel)
    return candidate if os.path.exists(candidate) else None


def emit(obj):
    with _emit_lock:
        print(json.dumps(obj, ensure_ascii=False), flush=True)


def urlopen_with_fallback(request, timeout=10):
    proxy = os.environ.get("TRACKDROP_PROXY", "").strip()

    def _open_once():
        if proxy:
            opener = urllib.request.build_opener(urllib.request.ProxyHandler({"http": proxy, "https": proxy}))
            return opener.open(request, timeout=timeout)
        # Default to IPv4 first to avoid multi-second IPv6 blackhole stalls;
        # fall back to system default (IPv6/dual-stack) if IPv4 fails.
        _ADDRINFO_TLS.ipv4_only = True
        try:
            return urllib.request.urlopen(request, timeout=timeout)
        except urllib.error.HTTPError:
            raise
        except Exception:
            _ADDRINFO_TLS.ipv4_only = False
            return urllib.request.urlopen(request, timeout=timeout)
        finally:
            _ADDRINFO_TLS.ipv4_only = False

    for attempt in range(3):
        try:
            return _open_once()
        except urllib.error.HTTPError as exc:
            if exc.code not in (429, 503) or attempt == 2:
                raise
            retry_after = exc.headers.get("Retry-After") if exc.headers else None
            try:
                delay = min(15.0, max(1.0, float(retry_after))) if retry_after else (1.5 * (2 ** attempt))
            except ValueError:
                delay = 1.5 * (2 ** attempt)
            time.sleep(delay)


def fetch_html_curl(url):
    curl = shutil.which("curl")
    if not curl:
        return ""
    for extra in (["-4"], []):
        try:
            res = subprocess.run(
                [curl, "-fsSL", *extra, "--max-time", "12", "-A", USER_AGENT,
                 "-H", "Accept-Language: en", url],
                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                encoding="utf-8", errors="replace", creationflags=_WIN_NO_WINDOW, timeout=15,
            )
            if res.returncode == 0 and res.stdout:
                return res.stdout
        except Exception:
            continue
    return ""


def resolve_short_url(url):
    request = urllib.request.Request(
        url.strip(), headers={"User-Agent": USER_AGENT, "Accept-Language": "en"}
    )
    with urlopen_with_fallback(request, timeout=15) as response:
        return response.geturl()


def normalize_spotify_url(url, resolver=resolve_short_url):
    """Turn a Spotify link into (kind, id, embed_url), or None."""
    cleaned = url.strip()
    match = SPOTIFY_PATTERN.search(cleaned)
    if not match and SHORT_SPOTIFY_PATTERN.search(cleaned):
        try:
            cleaned = resolver(cleaned)
        except Exception:
            return None
        match = SPOTIFY_PATTERN.search(cleaned)
    if not match:
        return None
    kind, identifier = match.group(1).lower(), match.group(2)
    return kind, identifier, f"https://open.spotify.com/embed/{kind}/{identifier}"


_EDITION_SUFFIX_RE = re.compile(
    r"[\[(]\s*(?:\d{4}\s+)?(?:remaster(?:ed)?|deluxe(?:\s+edition)?|bonus\s+track|explicit|clean|mono|stereo|single\s+version|album\s+version)[^)\]]*[\])]"
    r"|\s+-\s+(?:\d{4}\s+)?(?:remaster(?:ed)?(?:\s+\d{4})?|single\s+version|album\s+version|bonus\s+track)\b.*$",
    re.IGNORECASE,
)


_PHONETIC_SUBS = (
    (re.compile(r"tch"), "ts"),
    (re.compile(r"([aeiou])h(?=[bcdfghjklmnpqrstvwxyz]|$)"), r"\1"),
    (re.compile(r"ey\b"), "e"),
    (re.compile(r"ae"), "e"),
    (re.compile(r"ea"), "e"),
    (re.compile(r"aa+"), "a"),
    (re.compile(r"ee+"), "i"),
    (re.compile(r"oo+"), "u"),
    (re.compile(r"([tdkgpb])h"), r"\1"),
)


def _phonetic_romanize(text):
    """Normalize common South-Asian romanization variants for fuzzy matching."""
    out = (text or "").casefold()
    for pat, repl in _PHONETIC_SUBS:
        out = pat.sub(repl, out)
    return re.sub(r"\s+", " ", out).strip()


def _phonetic_artist(text):
    """Normalize Indian/regional artist transliteration variants (e.g. Ajai/Ajay, Chakravarthi/Chakraborty, Mohd/Mohammed)."""
    out = _phonetic_romanize(text)
    out = re.sub(r"\b(?:moh?d|mo[ah]*m+[ae]d|muham+[ae]d)\b", "mohamad", out)
    out = out.replace("v", "b").replace("y", "i").replace("ch", "c")
    return re.sub(r"\s+", " ", out).strip()


def _expand_romanization_queries(query, max_variants=2):
    """Generate alternate romanization spellings for search APIs."""
    q = (query or "").strip()
    if len(q) < 4:
        return []
    variants = []
    # 1. Consonant-cluster / silent-h variants (e.g. Ratchasan <-> Ratsasan, Sohneya -> Soneya).
    v1 = q
    if re.search(r"tch", v1, re.IGNORECASE):
        v1 = re.sub(r"tch", "ts", v1, flags=re.IGNORECASE)
    elif re.search(r"ts", v1, re.IGNORECASE):
        v1 = re.sub(r"ts", "tch", v1, flags=re.IGNORECASE)
    v1 = re.sub(r"([aeiou])h(?=[bcdfghjklmnpqrstvwxyz]|\b)", r"\1", v1, flags=re.IGNORECASE)
    if v1.casefold() != q.casefold():
        variants.append(v1)
    # 2. Long-vowel / aspirate simplification (e.g. Vidaamuyarchi -> Vidamuyarchi, Kalyaana Thaen -> Kalyana Then).
    v2 = re.sub(r"aa+", "a", q, flags=re.IGNORECASE)
    v2 = re.sub(r"ee+", "i", v2, flags=re.IGNORECASE)
    v2 = re.sub(r"oo+", "u", v2, flags=re.IGNORECASE)
    v2 = re.sub(r"ae", "e", v2, flags=re.IGNORECASE)
    if v2.casefold() == q.casefold():
        v2 = re.sub(r"([tdkgpb])h", r"\1", q, flags=re.IGNORECASE)
    if v2.casefold() != q.casefold() and all(v2.casefold() != x.casefold() for x in variants):
        variants.append(v2)
    return variants[:max_variants]


def clean_text(text):
    decomposed = unicodedata.normalize("NFKD", text or "")
    stripped = "".join(
        ch for ch in decomposed
        if not (unicodedata.category(ch) == "Mn" and 0x0300 <= ord(ch) <= 0x036F)
    )
    text = unicodedata.normalize("NFC", stripped).casefold()
    text = re.sub(r"\(feat\.[^)]*\)|\(ft\.[^)]*\)|feat\.?\s+[\w\s,&]+", " ", text)
    text = re.sub(
        r"[\[(]\s*(?:from(?:\s+|\")[^)\]]+|original\s+(?:motion\s+picture\s+)?soundtrack|soundtrack|ost)\s*[\])]"
        r"|\s+-\s+(?:from\s+\"?[^\"-]+\"?|language\s*:.*$)",
        " ",
        text,
    )
    text = _EDITION_SUFFIX_RE.sub(" ", text)
    normalized = "".join(
        ch if (ch.isalnum() or unicodedata.category(ch) in ("Mn", "Mc")) else " "
        for ch in text
    )
    return re.sub(r"\s+", " ", normalized).strip()


def sanitize_filename(text, max_length=80):
    text = re.sub(r'[<>:"/\\|?*\x00-\x1f]', " ", text or "").strip(" .")
    text = re.sub(r"\s+", " ", text)
    return (text[:max_length].rstrip(" .") or "Unknown")


def parse_embed(html, embed_url):
    match = NEXT_DATA.search(html)
    if not match:
        raise RuntimeError("Spotify's embed page did not contain playlist data")
    data = json.loads(match.group(1))
    entity = (
        data.get("props", {})
        .get("pageProps", {})
        .get("state", {})
        .get("data", {})
        .get("entity")
    )
    if not isinstance(entity, dict):
        raise RuntimeError("Spotify's embed page did not contain playlist data")
    cover = ""
    sources = (entity.get("coverArt") or {}).get("sources") or []
    if sources:
        cover = sources[0].get("url", "")
    if not cover:
        images = (entity.get("visualIdentity") or {}).get("image") or []
        if images:
            best = max(images, key=lambda img: img.get("maxWidth") or 0)
            cover = best.get("url", "")

    entries = entity.get("trackList")
    entity_type = (entity.get("type") or entity.get("entityType") or "").lower()
    if entries is None and entity_type == "track":
        entries = [entity]
    entries = entries or []

    release_date = ((entity.get("releaseDate") or {}).get("isoString") or "")[:10]
    entity_title = (entity.get("title") or entity.get("name") or "").strip()
    album_name = entity_title if entity_type == "album" else ""

    tracks = []
    for i, entry in enumerate(entries, 1):
        artist = (entry.get("subtitle") or "").replace("\xa0", " ").strip()
        if not artist and isinstance(entry.get("artists"), list):
            artist = ", ".join(
                a.get("name", "").strip()
                for a in entry["artists"]
                if isinstance(a, dict) and a.get("name")
            )
        if not artist and entity_type == "artist":
            artist = entity_title
        entry_date = ((entry.get("releaseDate") or {}).get("isoString") or "")[:10] or release_date
        tracks.append({
            "index": i,
            "title": (entry.get("title") or "").strip(),
            "artist": artist,
            "album": album_name,
            "date": entry_date,
            "duration_ms": int(entry.get("duration") or 0),
            "uri": entry.get("uri", ""),
            "preview": (entry.get("audioPreview") or {}).get("url", ""),
        })
    total_tracks = int(entity.get("trackCount") or (entity.get("tracks") or {}).get("total") or 0)
    truncated = entity_type == "playlist" and (
        (total_tracks > len(tracks)) or len(tracks) >= 95
    )
    out = {
        "title": (entity.get("title") or entity.get("name") or "").strip(),
        "subtitle": (entity.get("subtitle") or "").strip(),
        "cover": cover,
        "type": entity.get("type", ""),
        "url": embed_url,
        "tracks": tracks,
    }
    if truncated:
        out["warning"] = (
            "Spotify's zero-login preview caps playlists at ~100 tracks. "
            "Add a free Spotify Client ID & Secret in Settings to load all tracks."
        )
    return out


def _spotify_api_token(client_id, client_secret):
    creds = base64.b64encode(f"{client_id}:{client_secret}".encode("utf-8")).decode("ascii")
    token_req = urllib.request.Request(
        "https://accounts.spotify.com/api/token",
        data=b"grant_type=client_credentials",
        headers={"Authorization": f"Basic {creds}", "Content-Type": "application/x-www-form-urlencoded"},
    )
    with urlopen_with_fallback(token_req, timeout=15) as resp:
        token = json.loads(resp.read().decode("utf-8")).get("access_token", "")
    if not token:
        raise RuntimeError("Spotify API did not return an access token")
    return token


def fetch_spotify_api(kind, identifier, client_id, client_secret):
    token = _spotify_api_token(client_id, client_secret)

    def api_get(api_url):
        req = urllib.request.Request(api_url, headers={"Authorization": f"Bearer {token}"})
        with urlopen_with_fallback(req, timeout=20) as resp:
            return json.loads(resp.read().decode("utf-8"))

    entity = api_get(f"https://api.spotify.com/v1/{kind}s/{identifier}")
    images = entity.get("images") or ((entity.get("album") or {}).get("images") or [])
    cover = images[0].get("url", "") if images else ""
    tracks = []

    if kind == "track":
        artists = ", ".join(a.get("name", "") for a in (entity.get("artists") or []) if a.get("name"))
        album = entity.get("album") or {}
        alb_artists = ", ".join(a.get("name", "") for a in (album.get("artists") or []) if a.get("name"))
        tracks.append({
            "index": 1,
            "disc": int(entity.get("disc_number") or 1),
            "title": (entity.get("name") or "").strip(),
            "artist": artists,
            "album": (album.get("name") or "").strip(),
            "album_artist": alb_artists or artists.split(",")[0].strip(),
            "date": (album.get("release_date") or "")[:10],
            "duration_ms": int(entity.get("duration_ms") or 0),
            "uri": entity.get("uri", ""),
            "isrc": ((entity.get("external_ids") or {}).get("isrc") or "").strip(),
            "cover": cover,
            "preview": entity.get("preview_url") or "",
        })
    elif kind == "artist":
        top = api_get(f"https://api.spotify.com/v1/artists/{identifier}/top-tracks?market=US")
        artist_name = (entity.get("name") or "").strip()
        for idx, track_obj in enumerate(top.get("tracks") or [], 1):
            if not isinstance(track_obj, dict) or not track_obj.get("name"):
                continue
            artists = ", ".join(a.get("name", "") for a in (track_obj.get("artists") or []) if a.get("name")) or artist_name
            tr_album = track_obj.get("album") or {}
            tr_alb_artists = ", ".join(a.get("name", "") for a in (tr_album.get("artists") or []) if a.get("name"))
            tr_imgs = tr_album.get("images") or []
            tracks.append({
                "index": idx,
                "disc": int(track_obj.get("disc_number") or 1),
                "title": (track_obj.get("name") or "").strip(),
                "artist": artists,
                "album": (tr_album.get("name") or "").strip(),
                "album_artist": tr_alb_artists or artist_name,
                "date": (tr_album.get("release_date") or "")[:10],
                "duration_ms": int(track_obj.get("duration_ms") or 0),
                "uri": track_obj.get("uri", ""),
                "isrc": ((track_obj.get("external_ids") or {}).get("isrc") or "").strip(),
                "cover": tr_imgs[0].get("url", "") if tr_imgs else cover,
                "preview": track_obj.get("preview_url") or "",
            })
    else:
        page = entity.get("tracks") or {}
        album_name = (entity.get("name") or "").strip() if kind == "album" else ""
        album_date = (entity.get("release_date") or "")[:10] if kind == "album" else ""
        album_artists = (
            ", ".join(a.get("name", "") for a in (entity.get("artists") or []) if a.get("name"))
            if kind == "album" else ""
        )
        idx = 1
        while page:
            for item in page.get("items") or []:
                track_obj = item.get("track") if kind == "playlist" else item
                if not isinstance(track_obj, dict) or not track_obj.get("name"):
                    continue
                artists = ", ".join(a.get("name", "") for a in (track_obj.get("artists") or []) if a.get("name"))
                tr_album = track_obj.get("album") or {}
                tr_alb_artists = ", ".join(a.get("name", "") for a in (tr_album.get("artists") or []) if a.get("name"))
                tracks.append({
                    "index": idx,
                    "disc": int(track_obj.get("disc_number") or 1),
                    "title": (track_obj.get("name") or "").strip(),
                    "artist": artists,
                    "album": album_name or (tr_album.get("name") or "").strip(),
                    "album_artist": album_artists or tr_alb_artists or artists.split(",")[0].strip(),
                    "date": album_date or (tr_album.get("release_date") or "")[:10],
                    "duration_ms": int(track_obj.get("duration_ms") or 0),
                    "uri": track_obj.get("uri", ""),
                    "isrc": ((track_obj.get("external_ids") or {}).get("isrc") or "").strip(),
                    "preview": track_obj.get("preview_url") or "",
                })
                idx += 1
            next_url = page.get("next")
            page = api_get(next_url) if next_url else None

    return {
        "title": (entity.get("name") or "").strip(),
        "subtitle": ((entity.get("owner") or {}).get("display_name") or "").strip(),
        "cover": cover,
        "type": kind,
        "url": f"https://open.spotify.com/{kind}/{identifier}",
        "tracks": tracks,
    }


def is_youtube_url(url):
    return bool(YOUTUBE_PATTERN.search((url or "").strip()))


def is_direct_ytdlp_url(url):
    cleaned = (url or "").strip()
    return bool(
        YOUTUBE_PATTERN.search(cleaned)
        or SOUNDCLOUD_PATTERN.search(cleaned)
        or BANDCAMP_PATTERN.search(cleaned)
    )


def parse_youtube_json(data, source_url):
    low = source_url.lower()
    is_playlist = data.get("_type") == "playlist" or isinstance(data.get("entries"), list)
    if is_playlist and ".bandcamp.com/album/" in low:
        kind = "album"
    elif is_playlist:
        kind = "playlist"
    else:
        kind = "track"
    entries = list(iter_entries(data.get("entries"))) if is_playlist else [data]
    thumbnails = data.get("thumbnails") or []
    cover = data.get("thumbnail") or (thumbnails[-1].get("url", "") if thumbnails else "")

    tracks = []
    for i, entry in enumerate(entries, 1):
        vid = entry.get("id") or ""
        entry_url = entry.get("webpage_url") or entry.get("url") or ""
        if entry_url and not entry_url.startswith("http") and vid and is_youtube_url(source_url):
            entry_url = "https://www.youtube.com/watch?v=" + vid
        if not entry_url and vid and is_youtube_url(source_url):
            entry_url = "https://www.youtube.com/watch?v=" + vid
        if not entry_url:
            continue
        artist = (
            entry.get("artist")
            or entry.get("creator")
            or entry.get("uploader")
            or entry.get("channel")
            or ""
        ).strip()
        raw_date = (entry.get("upload_date") or "").strip()
        date_str = f"{raw_date[:4]}-{raw_date[4:6]}-{raw_date[6:8]}" if len(raw_date) == 8 else ""
        tracks.append({
            "index": i,
            "title": (entry.get("title") or "Unknown").strip(),
            "artist": artist,
            "album": (entry.get("album") or data.get("album") or "").strip(),
            "date": date_str,
            "duration_ms": int((entry.get("duration") or 0) * 1000),
            "uri": entry_url,
            "directUrl": entry_url,
            "preview": "",
        })
    default_title = "SoundCloud" if SOUNDCLOUD_PATTERN.search(source_url) else (
        "Bandcamp" if BANDCAMP_PATTERN.search(source_url) else "YouTube"
    )
    return {
        "title": (data.get("title") or data.get("playlist_title") or default_title).strip(),
        "subtitle": (data.get("uploader") or data.get("channel") or "").strip(),
        "cover": cover,
        "type": kind,
        "url": source_url,
        "tracks": tracks,
    }


def _ytdlp_extra_args():
    extra = []
    cookies = os.environ.get("TRACKDROP_COOKIES", "").strip()
    if cookies:
        if "/" in cookies or "\\" in cookies or cookies.lower().endswith(".txt"):
            extra += ["--cookies", cookies]
        else:
            extra += ["--cookies-from-browser", cookies]
    proxy = os.environ.get("TRACKDROP_PROXY", "").strip()
    if proxy:
        extra += ["--proxy", proxy]
    return extra


def fetch_youtube(url):
    cleaned = url.strip()
    low = cleaned.lower()
    is_pl = (
        ("/playlist" in low and "list=" in low)
        or ("soundcloud.com/" in low and "/sets/" in low)
        or (".bandcamp.com/album/" in low)
    )
    args = ["--dump-single-json"]
    args.append("--flat-playlist" if is_pl else "--no-playlist")
    args.append(cleaned)
    result = subprocess.run(
        [YTDLP, "--no-warnings", "--force-ipv4", *_ytdlp_extra_args(), *args],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
        encoding="utf-8", errors="replace", creationflags=_WIN_NO_WINDOW, timeout=60,
    )
    if result.returncode != 0 and any(
        msg in (result.stderr or "").lower()
        for msg in ("network is unreachable", "address family not supported", "no route to host")
    ):
        result = subprocess.run(
            [YTDLP, "--no-warnings", *_ytdlp_extra_args(), *args],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
            encoding="utf-8", errors="replace", creationflags=_WIN_NO_WINDOW, timeout=60,
        )
    if result.returncode != 0 or not result.stdout.strip():
        err = result.stderr.strip().splitlines()[-1] if result.stderr.strip() else "Could not read link"
        raise RuntimeError(err)
    return parse_youtube_json(json.loads(result.stdout), cleaned)


def is_apple_music_url(url):
    return bool(APPLE_MUSIC_PATTERN.search((url or "").strip()))


def _apple_artwork_url(artwork):
    if not isinstance(artwork, dict):
        return ""
    raw = (artwork.get("url") or "").strip()
    if not raw:
        return ""
    return raw.replace("{w}", "600").replace("{h}", "600").replace("{f}", "jpg")


def _walk_apple_items(node, seen_ids, tracks, fallback_album="", fallback_artist=""):
    if isinstance(node, list):
        for item in node:
            _walk_apple_items(item, seen_ids, tracks, fallback_album, fallback_artist)
        return
    if not isinstance(node, dict):
        return
    kind = (
        node.get("trackNumber") is not None
        or (node.get("playParams") or {}).get("kind") == "song"
        or node.get("type") == "songs"
    )
    attrs = node.get("attributes") if isinstance(node.get("attributes"), dict) else node
    title = (attrs.get("name") or attrs.get("title") or "").strip()
    duration_ms = int(attrs.get("durationInMillis") or attrs.get("duration") or 0)
    track_id = str(
        node.get("id")
        or (attrs.get("playParams") or {}).get("id")
        or (node.get("contentDescriptor") or {}).get("identifiers", {}).get("storeAdamID")
        or ""
    ).strip()
    if (kind or (duration_ms > 0 and title)) and title:
        key = track_id or title.casefold()
        if key not in seen_ids:
            seen_ids.add(key)
            artist = (attrs.get("artistName") or fallback_artist or "").strip()
            album = (attrs.get("albumName") or fallback_album or "").strip()
            date = (attrs.get("releaseDate") or "")[:10]
            previews = attrs.get("previews") or []
            preview_url = previews[0].get("url", "") if previews and isinstance(previews[0], dict) else ""
            tracks.append({
                "index": len(tracks) + 1,
                "title": title,
                "artist": artist,
                "album": album,
                "date": date,
                "duration_ms": duration_ms,
                "uri": f"apple:track:{track_id}" if track_id else "",
                "preview": preview_url,
            })
        return
    for value in node.values():
        if isinstance(value, (dict, list)):
            _walk_apple_items(value, seen_ids, tracks, fallback_album, fallback_artist)


def parse_apple_music_html(html, source_url):
    match = APPLE_MUSIC_PATTERN.search(source_url.strip())
    raw_kind = match.group(1).lower() if match else "album"
    parsed_q = urllib.parse.parse_qs(urllib.parse.urlparse(source_url).query)
    selected_song_id = (parsed_q.get("i") or [""])[0].strip()
    kind = "track" if (raw_kind == "song" or selected_song_id) else raw_kind

    title = ""
    subtitle = ""
    cover = ""
    tracks = []
    seen_ids = set()

    ld_match = APPLE_LD_JSON.search(html)
    if ld_match:
        try:
            ld = json.loads(ld_match.group(1))
            if isinstance(ld, list) and ld:
                ld = ld[0]
            if isinstance(ld, dict):
                title = (ld.get("name") or "").strip()
                author = ld.get("byArtist") or ld.get("author") or {}
                if isinstance(author, list) and author:
                    author = author[0]
                if isinstance(author, dict):
                    subtitle = (author.get("name") or "").strip()
                img = ld.get("image")
                if isinstance(img, str):
                    cover = img.strip()
        except json.JSONDecodeError:
            pass

    ser_match = APPLE_SERIALIZED_DATA.search(html)
    if ser_match:
        try:
            ser_data = json.loads(ser_match.group(1))
            _walk_apple_items(ser_data, seen_ids, tracks, fallback_album=title, fallback_artist=subtitle)
            if not cover:
                og = re.search(r'<meta[^>]+property=["\']og:image["\'][^>]+content=["\']([^"\']+)', html)
                if og:
                    cover = og.group(1).strip()
        except json.JSONDecodeError:
            pass

    if not tracks and ld_match:
        try:
            ld = json.loads(ld_match.group(1))
            for item in (ld.get("track") or []):
                if not isinstance(item, dict):
                    continue
                t_name = (item.get("name") or "").strip()
                if not t_name:
                    continue
                t_artist = subtitle
                if isinstance(item.get("byArtist"), dict):
                    t_artist = (item["byArtist"].get("name") or subtitle).strip()
                tracks.append({
                    "index": len(tracks) + 1,
                    "title": t_name,
                    "artist": t_artist,
                    "album": title,
                    "date": "",
                    "duration_ms": 0,
                    "uri": "",
                    "preview": "",
                })
        except Exception:
            pass

    if selected_song_id and tracks:
        matching = [t for t in tracks if t.get("uri") == f"apple:track:{selected_song_id}"]
        if matching:
            matching[0]["index"] = 1
            tracks = matching

    if not title:
        og_t = re.search(r'<meta[^>]+property=["\']og:title["\'][^>]+content=["\']([^"\']+)', html)
        title = og_t.group(1).strip() if og_t else "Apple Music"
    if not tracks:
        raise ValueError("No tracks found in that Apple Music link")

    return {
        "title": title,
        "subtitle": subtitle,
        "cover": cover,
        "type": kind,
        "url": source_url.strip(),
        "tracks": tracks,
    }


def fetch_apple_music(url, html_file=None):
    if html_file:
        with open(html_file, encoding="utf-8") as f:
            html = f.read()
    else:
        html = ""
        try:
            request = urllib.request.Request(
                url.strip(), headers={"User-Agent": USER_AGENT, "Accept-Language": "en"}
            )
            with urlopen_with_fallback(request, timeout=12) as response:
                html = response.read().decode("utf-8", "replace")
        except Exception:
            html = fetch_html_curl(url.strip())
            if not html:
                raise
    return parse_apple_music_html(html, url)


def is_jiosaavn_url(url):
    return bool(JIOSAAVN_PATTERN.search((url or "").strip()))


def _jiosaavn_api(call, params=None):
    q = {"__call": call, "_format": "json", "_marker": "0", "api_version": "4", "ctx": "web6dot0"}
    if params:
        q.update(params)
    url = "https://www.jiosaavn.com/api.php?" + urllib.parse.urlencode(q)
    req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    with urlopen_with_fallback(req, timeout=12) as resp:
        return json.loads(resp.read().decode("utf-8", "replace"))


def _jiosaavn_cover(raw):
    return (raw or "").replace("150x150", "500x500").replace("50x50", "500x500").strip()


def _jiosaavn_song_to_track(song, index, fallback_album=""):
    mi = song.get("more_info") if isinstance(song.get("more_info"), dict) else {}
    artists_list = (mi.get("artistMap") or {}).get("primary_artists") or []
    artists = ", ".join(a.get("name", "") for a in artists_list if a.get("name"))
    if not artists:
        artists = (mi.get("singers") or mi.get("music") or song.get("subtitle") or "").strip()
    sid = str(song.get("id") or "").strip()
    enc = (mi.get("encrypted_media_url") or "").strip()
    return {
        "index": index,
        "title": html.unescape(song.get("title") or song.get("song") or "Unknown").strip(),
        "artist": html.unescape(artists),
        "album": html.unescape(mi.get("album") or fallback_album or "").strip(),
        "album_artist": html.unescape(mi.get("music") or artists.split(",")[0]).strip(),
        "date": (mi.get("release_date") or song.get("year") or "")[:10],
        "duration_ms": int(float(mi.get("duration") or song.get("duration") or 0) * 1000),
        "uri": f"jiosaavn:track:{sid}" if sid else "",
        "directUrl": f"jiosaavn://{sid}" if sid else "",
        "jiosaavn_enc": enc,
        "jiosaavn_320": str(mi.get("320kbps") or "").lower() == "true",
        "cover": _jiosaavn_cover(song.get("image") or ""),
        "preview": "",
    }


def parse_jiosaavn_data(data, kind, source_url):
    entity_type = "track" if kind == "song" else ("album" if kind == "album" else "playlist")
    if kind == "song":
        songs = data.get("songs") or ([data] if data.get("id") else [])
        title = (songs[0].get("title") or "JioSaavn") if songs else "JioSaavn"
        subtitle = (songs[0].get("subtitle") or "") if songs else ""
        cover = _jiosaavn_cover(songs[0].get("image") if songs else "")
    else:
        songs = data.get("list") or data.get("songs") or []
        title = (data.get("title") or data.get("listname") or "JioSaavn").strip()
        subtitle = (data.get("subtitle") or data.get("header_desc") or "").strip()
        cover = _jiosaavn_cover(data.get("image") or "")
    tracks = [_jiosaavn_song_to_track(s, i, fallback_album=title if entity_type == "album" else "")
              for i, s in enumerate(songs, 1) if isinstance(s, dict)]
    if not tracks:
        raise ValueError("No tracks found in that JioSaavn link")
    return {
        "title": title,
        "subtitle": subtitle,
        "cover": cover,
        "type": entity_type,
        "url": source_url.strip(),
        "tracks": tracks,
    }


def fetch_jiosaavn(url):
    match = JIOSAAVN_PATTERN.search(url.strip())
    if not match:
        raise ValueError("Invalid JioSaavn link")
    raw_kind, token = match.group(1).lower(), match.group(2)
    api_kind = "song" if raw_kind == "song" else ("album" if raw_kind == "album" else "playlist")
    data = _jiosaavn_api("webapi.get", {"token": token, "type": api_kind, "includeMetaTags": "0"})
    return parse_jiosaavn_data(data, api_kind, url)


def parse_jiosaavn_search_results(results):
    candidates = []
    for song in results or []:
        if not isinstance(song, dict):
            continue
        mi = song.get("more_info") if isinstance(song.get("more_info"), dict) else {}
        sid = str(song.get("id") or "").strip()
        enc = (mi.get("encrypted_media_url") or "").strip()
        if not sid or not enc:
            continue
        artists_list = (mi.get("artistMap") or {}).get("primary_artists") or []
        artists = ", ".join(a.get("name", "") for a in artists_list if a.get("name"))
        if not artists:
            artists = (mi.get("singers") or mi.get("music") or song.get("subtitle") or "").strip()
        candidates.append({
            "id": sid,
            "title": html.unescape(song.get("title") or song.get("song") or "").strip(),
            "channel": html.unescape(artists) or "JioSaavn",
            "artist": html.unescape(artists),
            "album": html.unescape(mi.get("album") or "").strip(),
            "duration": float(mi.get("duration") or song.get("duration") or 0),
            "webpage_url": f"jiosaavn://{sid}",
            "jiosaavn_enc": enc,
            "jiosaavn_320": str(mi.get("320kbps") or "").lower() == "true",
        })
    return candidates


def search_jiosaavn_matches(track):
    lead_raw = (track.get("artist") or "").split(",")[0].strip()
    lead_words = lead_raw.split()
    lead = " ".join(lead_words[:3]) if len(lead_words) > 3 else lead_raw
    title = _search_title(track.get("title") or "") or (track.get("title") or "").strip()
    album = _search_title(track.get("album") or "") or (track.get("album") or "").strip()
    queries = [q for q in (f"{title} {lead}".strip(), title) if q]
    for alt in _expand_romanization_queries(title, max_variants=1):
        if lead:
            queries.append(f"{alt} {lead}".strip())
        queries.append(alt)
    if album:
        queries.append(f"{title} {album}".strip())
    all_cands = []
    seen_urls = set()
    for query in dict.fromkeys(queries):
        try:
            data = _jiosaavn_api("search.getResults", {"q": query, "n": "10"})
            cands = parse_jiosaavn_search_results(data.get("results") or [])
            for cand in cands:
                u = cand.get("webpage_url") or ""
                if u not in seen_urls:
                    seen_urls.add(u)
                    all_cands.append(cand)
            if all_cands:
                ranked = ranked_matches(track, all_cands)
                if any(m.get("confidence") != "low" for m in ranked):
                    return ranked
        except Exception:
            continue
    return ranked_matches(track, all_cands) if all_cands else []


def jiosaavn_stream_url(enc_url, high_bitrate=True):
    bitrate = "320" if high_bitrate else "160"
    data = _jiosaavn_api("song.generateAuthToken", {"url": enc_url, "bitrate": bitrate})
    auth_url = (data.get("auth_url") or "").strip()
    if not auth_url and high_bitrate:
        data = _jiosaavn_api("song.generateAuthToken", {"url": enc_url, "bitrate": "160"})
        auth_url = (data.get("auth_url") or "").strip()
    return auth_url


def is_deezer_url(url):
    return bool(DEEZER_PATTERN.search((url or "").strip()))


def _deezer_api(path):
    url = "https://api.deezer.com/" + path.lstrip("/")
    req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    with urlopen_with_fallback(req, timeout=12) as resp:
        return json.loads(resp.read().decode("utf-8", "replace"))


def _deezer_song_to_track(song, index, fallback_album="", fallback_artist=""):
    artist_obj = song.get("artist") if isinstance(song.get("artist"), dict) else {}
    album_obj = song.get("album") if isinstance(song.get("album"), dict) else {}
    contributors = song.get("contributors") if isinstance(song.get("contributors"), list) else []
    artists = ", ".join(c.get("name", "") for c in contributors if isinstance(c, dict) and c.get("name"))
    if not artists:
        artists = (artist_obj.get("name") or fallback_artist or "").strip()
    tid = str(song.get("id") or "").strip()
    return {
        "index": index,
        "title": (song.get("title") or song.get("title_short") or "Unknown").strip(),
        "artist": artists,
        "album": (album_obj.get("title") or fallback_album or "").strip(),
        "album_artist": (artist_obj.get("name") or fallback_artist or artists.split(",")[0]).strip(),
        "date": (song.get("release_date") or album_obj.get("release_date") or "")[:10],
        "duration_ms": int(float(song.get("duration") or 0) * 1000),
        "isrc": (song.get("isrc") or "").strip(),
        "cover": ((album_obj.get("cover_xl") or album_obj.get("cover_big") or "").strip()),
        "uri": f"deezer:track:{tid}" if tid else "",
        "preview": (song.get("preview") or "").strip(),
    }


def parse_deezer_data(data, kind, source_url):
    if not isinstance(data, dict) or data.get("error"):
        msg = (data.get("error") or {}).get("message") if isinstance(data, dict) else ""
        raise ValueError(msg or "Could not load that Deezer link")
    if kind == "track":
        title = (data.get("title") or "Deezer").strip()
        artist = ((data.get("artist") or {}).get("name") or "").strip()
        cover = ((data.get("album") or {}).get("cover_xl") or (data.get("album") or {}).get("cover_big") or "").strip()
        tracks = [_deezer_song_to_track(data, 1)]
    else:
        raw_tracks = (data.get("tracks") or {}).get("data") or []
        title = (data.get("title") or "Deezer").strip()
        if kind == "album":
            artist = ((data.get("artist") or {}).get("name") or "").strip()
            cover = (data.get("cover_xl") or data.get("cover_big") or "").strip()
        else:
            artist = ((data.get("creator") or {}).get("name") or "").strip()
            cover = (data.get("picture_xl") or data.get("picture_big") or "").strip()
        tracks = [
            _deezer_song_to_track(t, i, fallback_album=title if kind == "album" else "", fallback_artist=artist if kind == "album" else "")
            for i, t in enumerate(raw_tracks, 1) if isinstance(t, dict)
        ]
    if not tracks:
        raise ValueError("No tracks found in that Deezer link")
    return {
        "title": title,
        "subtitle": artist,
        "cover": cover,
        "type": kind,
        "url": source_url.strip(),
        "tracks": tracks,
    }


def fetch_deezer(url):
    match = DEEZER_PATTERN.search(url.strip())
    if not match:
        raise ValueError("Invalid Deezer link")
    kind, item_id = match.group(1).lower(), match.group(2)
    data = _deezer_api(f"{kind}/{item_id}")
    if kind == "artist":
        top = _deezer_api(f"artist/{item_id}/top?limit=50")
        name = (data.get("name") or "Deezer Artist").strip()
        raw_top = top.get("data") or []
        if not raw_top and name:
            raw_top = _deezer_api("search/track?" + urllib.parse.urlencode({"q": f'artist:"{name}"', "limit": "25"})).get("data") or []
        cover = (data.get("picture_xl") or data.get("picture_big") or "").strip()
        tracks = [
            _deezer_song_to_track(t, i, fallback_artist=name)
            for i, t in enumerate(raw_top, 1) if isinstance(t, dict)
        ]
        if not tracks:
            raise ValueError("No tracks found for that Deezer artist")
        return {
            "title": name,
            "subtitle": "Top tracks",
            "cover": cover,
            "type": "artist",
            "url": url.strip(),
            "tracks": tracks,
        }
    return parse_deezer_data(data, kind, url)


def _deezer_track_key(track_id):
    h = hashlib.md5(str(track_id).encode("ascii")).hexdigest().encode("ascii")
    secret = b"g4el58wc0zvf9na1"
    return bytes(h[i] ^ h[i + 16] ^ secret[i] for i in range(16))


def _deezer_decrypt_chunk(chunk, key):
    from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
    iv = b"\x00\x01\x02\x03\x04\x05\x06\x07"
    cipher = Cipher(algorithms.Blowfish(key), modes.CBC(iv))
    decryptor = cipher.decryptor()
    return decryptor.update(chunk) + decryptor.finalize()


def _deezer_gw_call(method, arl, api_token="null", payload=None):
    url = (
        f"https://www.deezer.com/ajax/gw-light.php?method={urllib.parse.quote(method)}"
        f"&input=3&api_version=1.0&api_token={urllib.parse.quote(api_token)}"
    )
    body = json.dumps(payload or {}).encode("utf-8")
    req = urllib.request.Request(
        url, data=body,
        headers={
            "User-Agent": USER_AGENT,
            "Content-Type": "application/json",
            "Cookie": f"arl={arl}",
        },
    )
    with urlopen_with_fallback(req, timeout=15) as resp:
        return json.loads(resp.read().decode("utf-8", "replace"))


def deezer_stream_info(track_id, arl, want_flac=True):
    """Fetch a signed Deezer CDN stream URL and format for track_id using an ARL token."""
    user = _deezer_gw_call("deezer.getUserData", arl)
    res = user.get("results") if isinstance(user, dict) else {}
    check_form = (res or {}).get("checkForm") or ""
    license_token = ((res or {}).get("USER") or {}).get("OPTIONS", {}).get("license_token") or ""
    if not check_form or not license_token:
        raise ValueError("Invalid or expired Deezer ARL token")
    song_resp = _deezer_gw_call("song.getData", arl, api_token=check_form, payload={"sng_id": str(track_id)})
    track_token = ((song_resp or {}).get("results") or {}).get("TRACK_TOKEN") or ""
    if not track_token:
        raise ValueError("Deezer track token unavailable")
    formats = ([{"cipher": "BF_CBC_STRIPE", "format": "FLAC"}] if want_flac else []) + [
        {"cipher": "BF_CBC_STRIPE", "format": "MP3_320"},
        {"cipher": "BF_CBC_STRIPE", "format": "MP3_128"},
    ]
    media_req = urllib.request.Request(
        "https://media.deezer.com/v1/get_url",
        data=json.dumps({
            "license_token": license_token,
            "media": [{"type": "FULL", "formats": formats}],
            "track_tokens": [track_token],
        }).encode("utf-8"),
        headers={"User-Agent": USER_AGENT, "Content-Type": "application/json"},
    )
    with urlopen_with_fallback(media_req, timeout=15) as resp:
        media_data = json.loads(resp.read().decode("utf-8", "replace"))
    item = ((media_data.get("data") or [{}])[0].get("media") or [{}])[0]
    sources = item.get("sources") or []
    if not sources or not sources[0].get("url"):
        raise ValueError("No Deezer stream URL returned (account may not allow this quality)")
    return sources[0]["url"], (item.get("format") or "MP3_320")


def deezer_download_audio(match, final_path, audio_format, quality):
    arl = os.environ.get("TRACKDROP_DEEZER_ARL", "").strip()
    track_id = str(match.get("deezer_id") or match.get("id") or "").strip()
    if not arl or not track_id:
        return False, "Missing Deezer ARL or track ID"
    try:
        want_flac = quality in ("0", "")
        stream_url, src_fmt = deezer_stream_info(track_id, arl, want_flac=want_flac)
    except Exception as exc:
        return False, f"Deezer stream failed: {exc}"
    raw_ext = ".flac" if "FLAC" in src_fmt.upper() else ".mp3"
    raw_path = final_path + ".dz" + raw_ext
    key = _deezer_track_key(track_id)
    try:
        req = urllib.request.Request(
            stream_url,
            headers={"User-Agent": USER_AGENT, "Referer": "https://www.jiosaavn.com/"},
        )
        with urlopen_with_fallback(req, timeout=60) as resp, open(raw_path, "wb") as out:
            idx = 0
            while True:
                buf = bytearray()
                while len(buf) < 2048:
                    part = resp.read(2048 - len(buf))
                    if not part:
                        break
                    buf.extend(part)
                if not buf:
                    break
                chunk = bytes(buf)
                if idx % 3 == 0 and len(chunk) == 2048:
                    chunk = _deezer_decrypt_chunk(chunk, key)
                out.write(chunk)
                idx += 1
        if audio_format == "original":
            target_path = os.path.splitext(final_path)[0] + raw_ext
            os.replace(raw_path, target_path)
            return True, ""
        ffmpeg = shutil.which("ffmpeg")
        if not ffmpeg:
            if os.path.exists(raw_path):
                os.remove(raw_path)
            return False, "ffmpeg is required to process Deezer audio"
        cmd = [ffmpeg, "-y", "-i", raw_path, "-vn"]
        if audio_format == "mp3":
            br = "320k" if quality in ("0", "320K", "") else quality.lower()
            cmd += ["-c:a", "libmp3lame", "-b:a", br]
        elif audio_format == "opus":
            br = "192k" if quality in ("0", "320K", "") else quality.lower()
            cmd += ["-c:a", "libopus", "-b:a", br]
        else:
            cmd += ["-c:a", "aac", "-b:a", "256k" if quality in ("0", "320K", "") else quality.lower()]
        cmd.append(final_path)
        run_cmd(cmd, check=True)
        return True, ""
    except Exception as exc:
        return False, f"Deezer download failed: {exc}"
    finally:
        if os.path.exists(raw_path):
            try:
                os.remove(raw_path)
            except OSError:
                pass


def parse_deezer_search_results(results):
    candidates = []
    for song in results or []:
        if not isinstance(song, dict) or not song.get("id"):
            continue
        tid = str(song["id"])
        artist_obj = song.get("artist") if isinstance(song.get("artist"), dict) else {}
        album_obj = song.get("album") if isinstance(song.get("album"), dict) else {}
        candidates.append({
            "id": tid,
            "title": (song.get("title") or "").strip(),
            "channel": "Deezer",
            "artist": (artist_obj.get("name") or "").strip(),
            "album": (album_obj.get("title") or "").strip(),
            "duration": float(song.get("duration") or 0),
            "webpage_url": (song.get("link") or f"https://www.deezer.com/track/{tid}").strip(),
            "deezer_id": tid,
        })
    return candidates


def search_deezer_matches(track):
    isrc = (track.get("isrc") or "").strip()
    if isrc:
        try:
            exact = _deezer_api(f"track/isrc:{urllib.parse.quote(isrc)}")
            if isinstance(exact, dict) and exact.get("id"):
                cands = parse_deezer_search_results([exact])
                if cands:
                    return [{
                        "id": cands[0]["id"],
                        "title": cands[0]["title"],
                        "channel": "Deezer",
                        "source": "Deezer",
                        "duration": cands[0]["duration"],
                        "url": cands[0]["webpage_url"],
                        "deezer_id": cands[0]["deezer_id"],
                        "score": 100.0,
                        "diff": 0.0,
                        "confidence": "good",
                    }]
        except Exception:
            pass
    lead = (track.get("artist") or "").split(",")[0].strip()
    title = _search_title(track.get("title") or "") or (track.get("title") or "").strip()
    query = f"{title} {lead}".strip()
    if not query:
        return []
    try:
        data = _deezer_api("search?" + urllib.parse.urlencode({"q": query, "limit": "4"}))
        cands = parse_deezer_search_results(data.get("data") or [])
        return ranked_matches(track, cands)
    except Exception:
        return []


def _parse_podcast_duration(raw):
    text = str(raw or "").strip()
    if not text:
        return 0
    if text.isdigit():
        return int(text) * 1000
    parts = [p for p in text.split(":") if p.isdigit()]
    if len(parts) == 2:
        return (int(parts[0]) * 60 + int(parts[1])) * 1000
    if len(parts) == 3:
        return (int(parts[0]) * 3600 + int(parts[1]) * 60 + int(parts[2])) * 1000
    return 0


def _norm_podcast_title(text):
    return re.sub(r"[^\w]+", "", (text or "").casefold()).strip()


def parse_rss_feed(xml_text, feed_url=""):
    root = ET.fromstring(xml_text.strip())
    ch = root.find("channel") if root.tag != "channel" else root
    if ch is None:
        ch = root
    itunes_ns = "{http://www.itunes.com/dtds/podcast-1.0.dtd}"
    show_title = (ch.findtext("title") or "Podcast").strip()
    author = (ch.findtext(f"{itunes_ns}author") or ch.findtext("author") or "").strip()
    show_img_el = ch.find(f"{itunes_ns}image")
    cover = show_img_el.attrib.get("href", "").strip() if show_img_el is not None else ""
    if not cover:
        cover = (ch.findtext("image/url") or "").strip()

    entries = []
    for item in ch.findall("item"):
        title = (item.findtext("title") or "").strip()
        enc = item.find("enclosure")
        enc_url = enc.attrib.get("url", "").strip() if enc is not None else ""
        enc_type = (enc.attrib.get("type", "") if enc is not None else "").lower().strip()
        if not enc_url or enc_type.startswith("video/"):
            continue
        pub_raw = (item.findtext("pubDate") or "").strip()
        pub_date = ""
        if pub_raw:
            try:
                pub_date = parsedate_to_datetime(pub_raw).strftime("%Y-%m-%d")
            except Exception:
                pub_date = pub_raw[:10]
        dur_ms = _parse_podcast_duration(item.findtext(f"{itunes_ns}duration") or "")
        ep_img = item.find(f"{itunes_ns}image")
        ep_cover = ep_img.attrib.get("href", "").strip() if ep_img is not None else ""
        entries.append({
            "title": title or "Episode",
            "artist": author,
            "date": pub_date,
            "duration_ms": dur_ms,
            "enclosure_url": enc_url,
            "enclosure_type": enc_type,
            "cover": ep_cover or cover,
        })
    if not entries:
        raise ValueError("No downloadable audio episodes found in that RSS feed")
    return {"title": show_title, "subtitle": author, "cover": cover, "url": feed_url, "entries": entries}


def score_itunes_podcast(item, show_name, publisher=""):
    if not isinstance(item, dict) or not item.get("feedUrl"):
        return -1
    col = (item.get("collectionName") or "").casefold().strip()
    art = (item.get("artistName") or "").casefold().strip()
    want_name = (show_name or "").casefold().strip()
    want_pub = (publisher or "").casefold().strip()
    score = 0
    if col and want_name:
        if col == want_name:
            score += 3
        elif want_name in col or col in want_name:
            score += 1
    if art and want_pub and (art == want_pub or want_pub in art or art in want_pub):
        score += 2
    return score


def resolve_podcast_rss(show_name, publisher="", description=""):
    if show_name:
        try:
            url = "https://itunes.apple.com/search?" + urllib.parse.urlencode({
                "term": show_name, "entity": "podcast", "limit": "10",
            })
            req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
            with urlopen_with_fallback(req, timeout=12) as resp:
                results = json.loads(resp.read().decode("utf-8", "replace")).get("results") or []
            best = max(results, key=lambda r: score_itunes_podcast(r, show_name, publisher), default=None)
            if best and score_itunes_podcast(best, show_name, publisher) >= 1:
                return best["feedUrl"].strip()
        except Exception:
            pass
    if description:
        for m in re.finditer(r"https?://[^\s<>\"')]+(?:rss|feed|\.xml)[^\s<>\"')]*", description, re.IGNORECASE):
            cand = m.group(0).rstrip(".,;:")
            if not any(bad in cand.lower() for bad in ("discord.", "patreon.", "instagram.", "twitter.", "x.com")):
                return cand
    return ""


def verify_podcast_feed(feed, show_name, spotify_episodes):
    ft = clean_text(feed.get("title") or "")
    sn = clean_text(show_name or "")
    ft_toks, sn_toks = set(ft.split()), set(sn.split())
    jacc = len(ft_toks & sn_toks) / max(1, len(ft_toks | sn_toks))
    title_ok = bool(ft and sn and (ft == sn or sn in ft or ft in sn or jacc >= 0.6))
    if title_ok:
        return True
    if not spotify_episodes or not feed.get("entries"):
        return False
    rss_titles = {_norm_podcast_title(e["title"]) for e in feed["entries"]}
    hits = sum(1 for ep in spotify_episodes if _norm_podcast_title(ep.get("title", "")) in rss_titles)
    denom = min(len(spotify_episodes), len(feed["entries"]))
    return denom > 0 and (hits / denom) >= 0.5


def match_podcast_episodes(spotify_episodes, feed_entries):
    used = set()
    matched = []
    norm_entries = [(_norm_podcast_title(e["title"]), e) for e in feed_entries]
    for idx, ep in enumerate(spotify_episodes, 1):
        want_norm = _norm_podcast_title(ep.get("title", ""))
        want_date = (ep.get("date") or "")[:10]
        want_dur = int(ep.get("duration_ms") or 0)
        picked = None
        for i, (enorm, entry) in enumerate(norm_entries):
            if i not in used and want_norm and enorm == want_norm:
                picked = (i, entry)
                break
        if picked is None:
            for i, (enorm, entry) in enumerate(norm_entries):
                if i not in used and want_norm and enorm and (want_norm in enorm or enorm in want_norm):
                    picked = (i, entry)
                    break
        if picked is None and want_date:
            for i, (_, entry) in enumerate(norm_entries):
                if i not in used and entry.get("date") == want_date:
                    if not want_dur or not entry.get("duration_ms") or abs(want_dur - entry["duration_ms"]) <= 60000:
                        picked = (i, entry)
                        break
        if picked is None:
            continue
        i, entry = picked
        used.add(i)
        matched.append({
            "index": idx,
            "title": ep.get("title") or entry["title"],
            "artist": ep.get("artist") or entry.get("artist") or "",
            "album": ep.get("album") or "",
            "album_artist": ep.get("artist") or entry.get("artist") or "",
            "date": ep.get("date") or entry.get("date") or "",
            "duration_ms": ep.get("duration_ms") or entry.get("duration_ms") or 0,
            "genre": "Podcast",
            "cover": ep.get("cover") or entry.get("cover") or "",
            "uri": ep.get("uri") or "",
            "directUrl": entry["enclosure_url"],
            "is_podcast": True,
            "preview": ep.get("preview") or "",
        })
    return matched


def _fetch_rss_feed(feed_url):
    req = urllib.request.Request(feed_url, headers={"User-Agent": USER_AGENT})
    with urlopen_with_fallback(req, timeout=20) as resp:
        xml_text = resp.read().decode("utf-8", "replace")
    return parse_rss_feed(xml_text, feed_url=feed_url)


def fetch_podcast(url):
    raw = (url or "").strip()
    if RSS_URL_PATTERN.search(raw):
        feed = _fetch_rss_feed(raw)
        tracks = [{
            "index": i,
            "title": e["title"],
            "artist": e["artist"] or feed["subtitle"],
            "album": feed["title"],
            "album_artist": feed["subtitle"],
            "date": e["date"],
            "duration_ms": e["duration_ms"],
            "genre": "Podcast",
            "cover": e["cover"] or feed["cover"],
            "uri": f"rss:episode:{i}",
            "directUrl": e["enclosure_url"],
            "is_podcast": True,
            "preview": "",
        } for i, e in enumerate(feed["entries"], 1)]
        return {"title": feed["title"], "subtitle": feed["subtitle"], "cover": feed["cover"],
                "type": "podcast", "url": raw, "tracks": tracks}

    am = APPLE_PODCAST_PATTERN.search(raw)
    if am:
        req = urllib.request.Request(
            f"https://itunes.apple.com/lookup?id={am.group(1)}&entity=podcast",
            headers={"User-Agent": USER_AGENT},
        )
        with urlopen_with_fallback(req, timeout=12) as resp:
            res = (json.loads(resp.read().decode("utf-8", "replace")).get("results") or [])
        feed_url = (res[0].get("feedUrl") or "").strip() if res else ""
        if not feed_url:
            raise ValueError("No public RSS feed found for that Apple Podcasts link")
        return fetch_podcast(feed_url)

    pm = PODCAST_PATTERN.search(raw)
    if not pm:
        raise ValueError("Invalid podcast link")
    kind, ident = pm.group(1).lower(), pm.group(2)
    cid = os.environ.get("SPOTIFY_CLIENT_ID", "").strip()
    csec = os.environ.get("SPOTIFY_CLIENT_SECRET", "").strip()
    show_name, publisher, desc, cover, sp_eps = "", "", "", "", []
    if cid and csec:
        token = _spotify_api_token(cid, csec)

        def _sp_get(path):
            r = urllib.request.Request(f"https://api.spotify.com/v1/{path}", headers={"Authorization": f"Bearer {token}"})
            with urlopen_with_fallback(r, timeout=15) as resp:
                return json.loads(resp.read().decode("utf-8"))

        if kind == "episode":
            ep = _sp_get(f"episodes/{ident}")
            show = ep.get("show") or {}
            show_name = (show.get("name") or "").strip()
            publisher = (show.get("publisher") or "").strip()
            desc = (show.get("description") or "") + " " + (ep.get("description") or "")
            imgs = show.get("images") or ep.get("images") or []
            cover = imgs[0].get("url", "") if imgs else ""
            sp_eps = [{
                "title": (ep.get("name") or "").strip(),
                "artist": publisher,
                "album": show_name,
                "date": (ep.get("release_date") or "")[:10],
                "duration_ms": int(ep.get("duration_ms") or 0),
                "cover": cover,
                "uri": f"spotify:episode:{ident}",
                "preview": ep.get("audio_preview_url") or "",
            }]
        else:
            show = _sp_get(f"shows/{ident}")
            show_name = (show.get("name") or "").strip()
            publisher = (show.get("publisher") or "").strip()
            desc = show.get("description") or ""
            imgs = show.get("images") or []
            cover = imgs[0].get("url", "") if imgs else ""
            next_url = f"shows/{ident}/episodes?limit=50"
            while next_url:
                page = _sp_get(next_url) if not next_url.startswith("http") else json.loads(
                    urlopen_with_fallback(urllib.request.Request(next_url, headers={"Authorization": f"Bearer {token}"}), timeout=15).read().decode("utf-8")
                )
                for ep in page.get("items") or []:
                    if not isinstance(ep, dict):
                        continue
                    sp_eps.append({
                        "title": (ep.get("name") or "").strip(),
                        "artist": publisher,
                        "album": show_name,
                        "date": (ep.get("release_date") or "")[:10],
                        "duration_ms": int(ep.get("duration_ms") or 0),
                        "cover": cover,
                        "uri": ep.get("uri") or "",
                        "preview": ep.get("audio_preview_url") or "",
                    })
                next_url = page.get("next") or ""
    else:
        embed_url = f"https://open.spotify.com/embed/{kind}/{ident}"
        req = urllib.request.Request(embed_url, headers={"User-Agent": USER_AGENT, "Accept-Language": "en"})
        html_doc = urlopen_with_fallback(req, timeout=12).read().decode("utf-8", "replace")
        parsed_emb = parse_embed(html_doc, embed_url)
        show_name = parsed_emb["subtitle"] or parsed_emb["title"]
        publisher = parsed_emb["subtitle"]
        cover = parsed_emb["cover"]
        sp_eps = parsed_emb["tracks"]
        if kind == "episode" and not sp_eps and parsed_emb.get("title"):
            sp_eps = [{
                "title": parsed_emb["title"],
                "artist": publisher,
                "album": show_name,
                "date": "",
                "duration_ms": 0,
                "cover": cover,
                "uri": f"spotify:episode:{ident}",
                "preview": "",
            }]

    rss_url = resolve_podcast_rss(show_name, publisher=publisher, description=desc)
    if not rss_url:
        raise ValueError(f"No public RSS feed found for '{show_name or ident}'")
    feed = _fetch_rss_feed(rss_url)
    if not verify_podcast_feed(feed, show_name, sp_eps):
        raise ValueError(f"Discovered RSS feed '{feed['title']}' did not match '{show_name}'")
    if sp_eps:
        tracks = match_podcast_episodes(sp_eps, feed["entries"])
    else:
        tracks = [{
            "index": i,
            "title": e["title"],
            "artist": publisher or e["artist"] or feed["subtitle"],
            "album": show_name or feed["title"],
            "album_artist": publisher or feed["subtitle"],
            "date": e["date"],
            "duration_ms": e["duration_ms"],
            "genre": "Podcast",
            "cover": cover or e["cover"] or feed["cover"],
            "uri": f"rss:episode:{i}",
            "directUrl": e["enclosure_url"],
            "is_podcast": True,
            "preview": "",
        } for i, e in enumerate(feed["entries"], 1)]
    if not tracks:
        raise ValueError(f"No matching audio episodes found in RSS feed for '{show_name}'")
    return {
        "title": show_name or feed["title"],
        "subtitle": publisher or feed["subtitle"],
        "cover": cover or feed["cover"],
        "type": "track" if kind == "episode" else "podcast",
        "url": raw,
        "tracks": tracks,
    }


def _parse_duration_ms_value(raw):
    val = (str(raw or "")).strip()
    if not val:
        return 0
    if ":" in val:
        return _parse_ms(val)
    try:
        num = float(val)
        return int(num) if num >= 10000 else int(num * 1000)
    except ValueError:
        return 0


def fetch_local_import(path_or_uri):
    """Load tracks from a local .csv (e.g. Exportify), .txt, or .json file."""
    raw = (path_or_uri or "").strip()
    if raw.startswith("file://"):
        raw = urllib.parse.unquote(urllib.parse.urlparse(raw).path)
    path = os.path.expanduser(raw)
    if not os.path.isfile(path):
        raise ValueError(f"File not found: {path}")
    ext = os.path.splitext(path)[1].lower()
    stem = os.path.splitext(os.path.basename(path))[0] or "Imported Playlist"
    tracks = []

    if ext == ".json":
        with open(path, encoding="utf-8-sig") as f:
            data = json.load(f)
        if isinstance(data, dict) and isinstance(data.get("tracks"), list):
            for i, t in enumerate(data["tracks"], 1):
                if isinstance(t, dict) and t.get("title"):
                    item = dict(t)
                    item.setdefault("index", i)
                    tracks.append(item)
            if not tracks:
                raise ValueError("No tracks found in JSON file")
            return {
                "title": (data.get("title") or stem).strip(),
                "subtitle": (data.get("subtitle") or "Imported JSON").strip(),
                "cover": (data.get("cover") or "").strip(),
                "type": "playlist",
                "url": path,
                "tracks": tracks,
            }
        if isinstance(data, list):
            for i, t in enumerate(data, 1):
                if isinstance(t, dict) and t.get("title"):
                    item = dict(t)
                    item.setdefault("index", i)
                    tracks.append(item)
    elif ext == ".csv":
        with open(path, encoding="utf-8-sig", newline="") as f:
            reader = csv.DictReader(f)
            for row in reader:
                norm = {(k or "").strip().lower(): (v or "").strip() for k, v in row.items()}
                title = (
                    norm.get("track name") or norm.get("title")
                    or norm.get("name") or norm.get("song") or ""
                )
                if not title:
                    continue
                artist = (
                    norm.get("artist name(s)") or norm.get("artists")
                    or norm.get("artist") or ""
                )
                album = norm.get("album name") or norm.get("album") or ""
                album_artist = (
                    norm.get("album artist name(s)") or norm.get("album artist")
                    or (artist.split(",")[0].strip() if artist else "")
                )
                dur_ms = _parse_duration_ms_value(
                    norm.get("track duration (ms)") or norm.get("duration (ms)")
                    or norm.get("duration") or ""
                )
                tracks.append({
                    "index": len(tracks) + 1,
                    "title": title,
                    "artist": artist.replace(";", ", "),
                    "album": album,
                    "album_artist": album_artist,
                    "date": (norm.get("album release date") or norm.get("release date") or norm.get("date") or "")[:10],
                    "duration_ms": dur_ms,
                    "isrc": norm.get("isrc") or "",
                    "uri": norm.get("track uri") or norm.get("spotify uri") or norm.get("uri") or "",
                })
    elif ext == ".txt":
        with open(path, encoding="utf-8-sig") as f:
            for line in f:
                s = line.strip()
                if not s or s.startswith("#"):
                    continue
                if re.match(r"^(?:https?://|spotify:)", s, re.IGNORECASE):
                    tracks.append({
                        "index": len(tracks) + 1,
                        "title": s,
                        "artist": "",
                        "customUrl": s if not s.lower().startswith("spotify") else "",
                        "uri": s if s.lower().startswith("spotify") else "",
                    })
                elif " - " in s:
                    artist, title = s.split(" - ", 1)
                    tracks.append({
                        "index": len(tracks) + 1,
                        "title": title.strip(),
                        "artist": artist.strip(),
                    })
                else:
                    tracks.append({
                        "index": len(tracks) + 1,
                        "title": s,
                        "artist": "",
                    })
    else:
        raise ValueError("Unsupported file type (expected .csv, .txt, or .json)")

    if not tracks:
        raise ValueError("No tracks found in that file")
    return {
        "title": stem,
        "subtitle": f"Imported {ext.lstrip('.').upper()}",
        "cover": "",
        "type": "playlist",
        "url": path,
        "tracks": tracks,
    }


def fetch_playlist(url, html_file=None):
    raw_url = (url or "").strip()
    if not html_file and (
        raw_url.startswith("file://")
        or os.path.splitext(os.path.expanduser(raw_url))[1].lower() in (".csv", ".txt", ".json")
    ):
        return fetch_local_import(raw_url)
    if not html_file and (PODCAST_PATTERN.search(raw_url) or APPLE_PODCAST_PATTERN.search(raw_url) or RSS_URL_PATTERN.search(raw_url)):
        return fetch_podcast(raw_url)
    if not html_file and is_jiosaavn_url(url):
        return fetch_jiosaavn(url)
    if not html_file and is_deezer_url(url):
        return fetch_deezer(url)
    if is_apple_music_url(url):
        return fetch_apple_music(url, html_file=html_file)
    if not html_file and is_direct_ytdlp_url(url):
        return fetch_youtube(url)
    parsed = normalize_spotify_url(url)
    if not parsed:
        raise ValueError("That is not a Spotify, Apple Music, Deezer, JioSaavn, YouTube, SoundCloud, or Bandcamp link")
    kind, identifier, embed_url = parsed
    api_error = ""
    if not html_file:
        cid = os.environ.get("SPOTIFY_CLIENT_ID", "").strip()
        csec = os.environ.get("SPOTIFY_CLIENT_SECRET", "").strip()
        if cid and csec:
            try:
                return fetch_spotify_api(kind, identifier, cid, csec)
            except urllib.error.HTTPError as exc:
                body = ""
                try:
                    body = exc.read().decode("utf-8", "replace").strip()
                except Exception:
                    pass
                if exc.code == 403 and "premium" in body.lower():
                    api_error = (
                        "Spotify API requires an active Spotify Premium subscription on the app owner's account "
                        "— using zero-login preview (~100-track cap)."
                    )
                else:
                    api_error = (
                        "Spotify API credentials failed — using zero-login preview (~100-track cap). "
                        "Check your Client ID & Secret in Settings."
                    )
            except Exception:
                api_error = (
                    "Spotify API credentials failed — using zero-login preview (~100-track cap). "
                    "Check your Client ID & Secret in Settings."
                )
    if html_file:
        with open(html_file, encoding="utf-8") as f:
            html = f.read()
    else:
        html = ""
        try:
            request = urllib.request.Request(
                embed_url, headers={"User-Agent": USER_AGENT, "Accept-Language": "en"}
            )
            with urlopen_with_fallback(request, timeout=10) as response:
                html = response.read().decode("utf-8", "replace")
        except Exception:
            html = fetch_html_curl(embed_url)
            if not html:
                raise
    res = parse_embed(html, embed_url)
    if api_error:
        res["warning"] = api_error
    return res


def search_jiosaavn_catalog(query):
    """Search JioSaavn for songs, albums, and playlists."""
    items = []
    try:
        songs = (_jiosaavn_api("search.getResults", {"q": query, "n": "10"}).get("results") or [])
        for s in songs:
            if not isinstance(s, dict):
                continue
            url = (s.get("perma_url") or "").strip()
            if not url:
                continue
            tr = _jiosaavn_song_to_track(s, 1)
            year = (tr.get("date") or "")[:4]
            sub = " · ".join(p for p in (tr["artist"], tr["album"], year) if p)
            items.append({
                "type": "track",
                "source": "JioSaavn",
                "title": tr["title"],
                "subtitle": sub,
                "duration_ms": tr["duration_ms"],
                "url": url,
                "cover": _jiosaavn_cover(s.get("image") or ""),
                "jiosaavn_320": tr["jiosaavn_320"],
            })
    except Exception:
        pass
    for call, kind in (("search.getAlbumResults", "album"), ("search.getPlaylistResults", "playlist")):
        try:
            res = (_jiosaavn_api(call, {"q": query, "n": "5"}).get("results") or [])
            for row in res:
                if not isinstance(row, dict):
                    continue
                url = (row.get("perma_url") or "").strip()
                if not url:
                    continue
                count = row.get("list_count") or row.get("numsongs") or ""
                year = str(row.get("year") or "").strip()[:4]
                lang = str(row.get("language") or "").strip().title()
                sub_parts = [html.unescape(row.get("subtitle") or "").strip(), year, lang]
                if str(count).isdigit() and int(count) > 0:
                    sub_parts.append(f"{count} tracks")
                items.append({
                    "type": kind,
                    "source": "JioSaavn",
                    "title": html.unescape(row.get("title") or "JioSaavn").strip(),
                    "subtitle": " · ".join(p for p in sub_parts if p),
                    "duration_ms": 0,
                    "url": url,
                    "cover": _jiosaavn_cover(row.get("image") or ""),
                    "jiosaavn_320": False,
                })
        except Exception:
            pass
    return items


def search_deezer_catalog(query):
    """Search Deezer's public API for tracks, albums, and playlists."""
    items = []
    for endpoint, kind in (("search/track", "track"), ("search/album", "album"), ("search/playlist", "playlist")):
        limit = "10" if kind == "track" else "5"
        try:
            data = _deezer_api(f"{endpoint}?" + urllib.parse.urlencode({"q": query, "limit": limit}))
            for row in data.get("data") or []:
                if not isinstance(row, dict) or not row.get("link"):
                    continue
                if kind == "track":
                    artist = ((row.get("artist") or {}).get("name") or "").strip()
                    album = ((row.get("album") or {}).get("title") or "").strip()
                    cover = ((row.get("album") or {}).get("cover_medium") or "").strip()
                    sub = " · ".join(p for p in (artist, album) if p)
                    dur_ms = int(float(row.get("duration") or 0) * 1000)
                elif kind == "album":
                    artist = ((row.get("artist") or {}).get("name") or "").strip()
                    nb = row.get("nb_tracks") or 0
                    cover = (row.get("cover_medium") or "").strip()
                    sub = " · ".join(p for p in (artist, f"{nb} tracks" if nb else "") if p)
                    dur_ms = 0
                else:
                    creator = ((row.get("user") or {}).get("name") or "").strip()
                    nb = row.get("nb_tracks") or 0
                    cover = (row.get("picture_medium") or "").strip()
                    sub = " · ".join(p for p in (creator, f"{nb} tracks" if nb else "") if p)
                    dur_ms = 0
                items.append({
                    "type": kind,
                    "source": "Deezer",
                    "title": (row.get("title") or "").strip(),
                    "subtitle": sub,
                    "duration_ms": dur_ms,
                    "url": row["link"].strip(),
                    "cover": cover,
                    "jiosaavn_320": False,
                })
        except Exception:
            pass
    return items


def _parse_spotify_search_results(data):
    items = []
    if not isinstance(data, dict):
        return items
    for t in (data.get("tracks") or {}).get("items") or []:
        if not isinstance(t, dict):
            continue
        url = ((t.get("external_urls") or {}).get("spotify") or "").strip()
        if not url:
            continue
        artists = ", ".join(a.get("name", "") for a in (t.get("artists") or []) if a.get("name"))
        album = ((t.get("album") or {}).get("name") or "").strip()
        imgs = (t.get("album") or {}).get("images") or []
        items.append({
            "type": "track",
            "source": "Spotify",
            "title": (t.get("name") or "").strip(),
            "subtitle": " · ".join(p for p in (artists, album) if p),
            "duration_ms": int(t.get("duration_ms") or 0),
            "url": url,
            "cover": imgs[0].get("url", "") if imgs else "",
            "jiosaavn_320": False,
        })
    for a in (data.get("albums") or {}).get("items") or []:
        if not isinstance(a, dict):
            continue
        url = ((a.get("external_urls") or {}).get("spotify") or "").strip()
        if not url:
            continue
        artists = ", ".join(ar.get("name", "") for ar in (a.get("artists") or []) if ar.get("name"))
        nb = a.get("total_tracks") or 0
        imgs = a.get("images") or []
        items.append({
            "type": "album",
            "source": "Spotify",
            "title": (a.get("name") or "").strip(),
            "subtitle": " · ".join(p for p in (artists, f"{nb} tracks" if nb else "") if p),
            "duration_ms": 0,
            "url": url,
            "cover": imgs[0].get("url", "") if imgs else "",
            "jiosaavn_320": False,
        })
    for p in (data.get("playlists") or {}).get("items") or []:
        if not isinstance(p, dict):
            continue
        url = ((p.get("external_urls") or {}).get("spotify") or "").strip()
        if not url:
            continue
        owner = ((p.get("owner") or {}).get("display_name") or "").strip()
        nb = (p.get("tracks") or {}).get("total") or 0
        imgs = p.get("images") or []
        items.append({
            "type": "playlist",
            "source": "Spotify",
            "title": (p.get("name") or "").strip(),
            "subtitle": " · ".join(x for x in (owner, f"{nb} tracks" if nb else "") if x),
            "duration_ms": 0,
            "url": url,
            "cover": imgs[0].get("url", "") if imgs else "",
            "jiosaavn_320": False,
        })
    return items


def search_spotify_catalog(query):
    """Search Spotify Web API for tracks, albums, and playlists when credentials are set."""
    cid = os.environ.get("SPOTIFY_CLIENT_ID", "").strip()
    csec = os.environ.get("SPOTIFY_CLIENT_SECRET", "").strip()
    if not cid or not csec:
        return []
    try:
        token = _spotify_api_token(cid, csec)
        url = "https://api.spotify.com/v1/search?" + urllib.parse.urlencode({
            "q": query, "type": "track,album,playlist", "limit": "10",
        })
        req = urllib.request.Request(url, headers={"Authorization": f"Bearer {token}"})
        with urlopen_with_fallback(req, timeout=15) as resp:
            return _parse_spotify_search_results(json.loads(resp.read().decode("utf-8")))
    except Exception:
        return []


def search_ytm_catalog(query):
    """Search YouTube Music for songs, albums, and playlists with full track details."""
    items = []
    song_urls = []
    ytm_url = "https://music.youtube.com/search?q=" + urllib.parse.quote_plus(query) + "#songs"
    result = run_ytdlp(["--flat-playlist", "--playlist-end", "8", "--dump-single-json", ytm_url], timeout=30)
    if result.returncode == 0 and result.stdout.strip():
        try:
            entries = json.loads(result.stdout).get("entries") or []
            for entry in iter_entries(entries):
                entry_url = (entry.get("webpage_url") or entry.get("url") or "").strip()
                if not entry_url.startswith("http") and entry.get("id"):
                    entry_url = "https://www.youtube.com/watch?v=" + entry["id"]
                if entry_url.startswith("http") and entry_url not in song_urls:
                    song_urls.append(entry_url)
        except json.JSONDecodeError:
            pass
    if song_urls:
        for c in fetch_candidate_metadata(song_urls[:8]):
            entry_url = (c.get("webpage_url") or "").strip()
            if not entry_url and c.get("id"):
                entry_url = "https://www.youtube.com/watch?v=" + c["id"]
            if not entry_url:
                continue
            artist = (c.get("artist") or c.get("channel") or c.get("uploader") or "").strip()
            album = (c.get("album") or "").strip()
            year = str(c.get("release_year") or (c.get("upload_date") or "")[:4] or "").strip()
            thumbs = c.get("thumbnails") or []
            cover = (c.get("thumbnail") or (thumbs[-1].get("url", "") if thumbs else "")).strip()
            items.append({
                "type": "track",
                "source": "YouTube Music",
                "title": (c.get("title") or "").strip(),
                "subtitle": " · ".join(p for p in (artist, album, year) if p),
                "duration_ms": int(float(c.get("duration") or 0) * 1000),
                "url": entry_url,
                "cover": cover,
                "jiosaavn_320": False,
            })
    for suffix, kind in (("#albums", "album"), ("#playlists", "playlist")):
        ytm_url = "https://music.youtube.com/search?q=" + urllib.parse.quote_plus(query) + suffix
        result = run_ytdlp(["--flat-playlist", "--playlist-end", "5", "--dump-single-json", ytm_url], timeout=30)
        if result.returncode != 0 or not result.stdout.strip():
            continue
        try:
            entries = json.loads(result.stdout).get("entries") or []
            for entry in iter_entries(entries):
                entry_url = (entry.get("webpage_url") or entry.get("url") or "").strip()
                if not entry_url.startswith("http"):
                    continue
                title = (entry.get("title") or "").strip()
                if not title:
                    continue
                channel = (entry.get("channel") or entry.get("uploader") or entry.get("artist") or "").strip()
                count = entry.get("playlist_count") or entry.get("n_entries") or ""
                sub_parts = [channel]
                if str(count).isdigit() and int(count) > 0:
                    sub_parts.append(f"{count} tracks")
                thumbs = entry.get("thumbnails") or []
                cover = thumbs[-1].get("url", "") if thumbs else ""
                items.append({
                    "type": kind,
                    "source": "YouTube Music",
                    "title": title,
                    "subtitle": " · ".join(p for p in sub_parts if p),
                    "duration_ms": 0,
                    "url": entry_url,
                    "cover": cover,
                    "jiosaavn_320": False,
                })
        except json.JSONDecodeError:
            continue
    return items


def search_podcast_catalog(query):
    """Search public podcasts via iTunes Search API."""
    items = []
    try:
        url = "https://itunes.apple.com/search?" + urllib.parse.urlencode({
            "term": query, "entity": "podcast", "limit": "6",
        })
        req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
        with urlopen_with_fallback(req, timeout=10) as resp:
            results = json.loads(resp.read().decode("utf-8", "replace")).get("results") or []
        for row in results:
            if not isinstance(row, dict) or not row.get("feedUrl"):
                continue
            artist = (row.get("artistName") or "").strip()
            count = row.get("trackCount") or 0
            sub = " · ".join(p for p in (artist, f"{count} episodes" if count else "") if p)
            items.append({
                "type": "podcast",
                "source": "Apple Podcasts",
                "title": (row.get("collectionName") or "").strip(),
                "subtitle": sub,
                "duration_ms": 0,
                "url": row["feedUrl"].strip(),
                "cover": (row.get("artworkUrl600") or row.get("artworkUrl100") or "").strip(),
                "jiosaavn_320": False,
            })
    except Exception:
        pass
    return items


def search_music(query):
    """Search JioSaavn, Deezer, Spotify (when configured), YouTube Music, and Podcasts in parallel."""
    q = (query or "").strip()
    if not q:
        return {"results": []}
    alt_queries = _expand_romanization_queries(q, max_variants=1)
    with concurrent.futures.ThreadPoolExecutor(max_workers=6) as pool:
        futs = [
            pool.submit(search_jiosaavn_catalog, q),
            pool.submit(search_deezer_catalog, q),
            pool.submit(search_spotify_catalog, q),
            pool.submit(search_ytm_catalog, q),
            pool.submit(search_podcast_catalog, q),
        ]
        for alt_q in alt_queries:
            futs.append(pool.submit(search_jiosaavn_catalog, alt_q))
        all_items = []
        seen = set()
        for f in futs:
            try:
                for it in f.result():
                    key = (it.get("type"), it.get("source"), it.get("url"))
                    if key not in seen:
                        seen.add(key)
                        all_items.append(it)
            except Exception:
                pass
    order = {"track": 0, "album": 1, "playlist": 2, "podcast": 3}
    src_order = {"JioSaavn": 0, "Spotify": 1, "Deezer": 2, "YouTube Music": 3, "Apple Podcasts": 4}
    all_items.sort(key=lambda it: (order.get(it.get("type"), 9), src_order.get(it.get("source"), 9)))
    return {"results": all_items}


def run_ytdlp(args, timeout=120):
    extra = _ytdlp_extra_args()
    res = subprocess.run(
        [YTDLP, "--no-warnings", "--no-playlist", "--force-ipv4", *extra, *args],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        encoding="utf-8",
        errors="replace",
        creationflags=_WIN_NO_WINDOW,
        timeout=timeout,
    )
    if res.returncode != 0 and any(
        msg in (res.stderr or "").lower()
        for msg in ("network is unreachable", "address family not supported", "no route to host")
    ):
        return subprocess.run(
            [YTDLP, "--no-warnings", "--no-playlist", *extra, *args],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            errors="replace",
            creationflags=_WIN_NO_WINDOW,
            timeout=timeout,
        )
    return res


def iter_entries(entries):
    for entry in entries or []:
        if not isinstance(entry, dict):
            continue
        if entry.get("entries"):
            yield from iter_entries(entry["entries"])
        else:
            yield entry


def _search_ytm(query, found, ytm_ids, songs_only=True):
    ytm = "https://music.youtube.com/search?q=" + urllib.parse.quote_plus(query)
    if songs_only:
        ytm += "#songs"
    result = run_ytdlp(["--flat-playlist", "--playlist-end", "8", "--dump-single-json", ytm], timeout=60)
    if result.returncode == 0 and result.stdout.strip():
        try:
            entries = json.loads(result.stdout).get("entries") or []
            for entry in iter_entries(entries):
                identifier = entry.get("id")
                entry_url = entry.get("url") or ""
                if entry.get("ie_key") == "Youtube" and identifier and "/watch?v=" in entry_url:
                    url = "https://www.youtube.com/watch?v=" + identifier
                    ytm_ids.add(identifier)
                    if url not in found:
                        found.append(url)
        except json.JSONDecodeError:
            pass


def _search_title(title):
    cleaned = re.sub(
        r"[\[(]\s*(?:from(?:\s+|\")[^)\]]+|original\s+(?:motion\s+picture\s+)?soundtrack|soundtrack|ost|feat\.[^)\]]+|ft\.[^)\]]+)\s*[\])]"
        r"|\s+-\s+(?:from\s+\"?[^\"-]+\"?|language\s*:.*$|(?:duet|solo|sad|happy|female|male|title\s+track|version)\b.*$)",
        " ",
        title or "",
        flags=re.IGNORECASE,
    )
    cleaned = _EDITION_SUFFIX_RE.sub(" ", cleaned)
    return re.sub(r"\s+", " ", cleaned).strip()


def _piped_base_url():
    return (os.environ.get("TRACKDROP_PIPED_URL") or "").strip().rstrip("/")


def _extract_youtube_id(url):
    u = (url or "").strip()
    m = re.search(r"(?:[?&]v=|youtu\.be/|/shorts/|/embed/)([A-Za-z0-9_-]{11})", u)
    return m.group(1) if m else ""


def _piped_search(query, limit=4):
    """Search a configured Piped or Invidious instance for YouTube video URLs."""
    base = _piped_base_url()
    if not base or not query:
        return []
    urls = []
    # 1. Piped API
    try:
        api = f"{base}/search?" + urllib.parse.urlencode({"q": query, "filter": "music_songs"})
        req = urllib.request.Request(api, headers={"User-Agent": USER_AGENT})
        with urlopen_with_fallback(req, timeout=12) as resp:
            data = json.loads(resp.read().decode("utf-8", "replace"))
        for item in (data.get("items") if isinstance(data, dict) else []) or []:
            vid = _extract_youtube_id(item.get("url") or "")
            if vid:
                w = "https://www.youtube.com/watch?v=" + vid
                if w not in urls:
                    urls.append(w)
            if len(urls) >= limit:
                return urls
    except Exception:
        pass
    # 2. Invidious API fallback
    try:
        api = f"{base}/api/v1/search?" + urllib.parse.urlencode({"q": query, "type": "video"})
        req = urllib.request.Request(api, headers={"User-Agent": USER_AGENT})
        with urlopen_with_fallback(req, timeout=12) as resp:
            rows = json.loads(resp.read().decode("utf-8", "replace"))
        for item in (rows if isinstance(rows, list) else []):
            vid = (item.get("videoId") or "").strip()
            if vid:
                w = "https://www.youtube.com/watch?v=" + vid
                if w not in urls:
                    urls.append(w)
            if len(urls) >= limit:
                break
    except Exception:
        pass
    return urls


def _piped_audio_stream_url(video_id):
    """Resolve the best audio-only stream URL and native extension from Piped or Invidious."""
    base = _piped_base_url()
    if not base or not video_id:
        return "", ""
    # 1. Piped streams endpoint
    try:
        req = urllib.request.Request(f"{base}/streams/{video_id}", headers={"User-Agent": USER_AGENT})
        with urlopen_with_fallback(req, timeout=12) as resp:
            data = json.loads(resp.read().decode("utf-8", "replace"))
        streams = (data.get("audioStreams") if isinstance(data, dict) else None) or []
        best = max(
            (s for s in streams if isinstance(s, dict) and s.get("url")),
            key=lambda s: (1 if "mp4" in (s.get("mimeType") or "").lower() else 0, int(s.get("bitrate") or 0)),
            default=None,
        )
        if best:
            mime = (best.get("mimeType") or "").lower()
            ext = "m4a" if "mp4" in mime else ("opus" if "opus" in mime else "webm")
            return best["url"], ext
    except Exception:
        pass
    # 2. Invidious videos endpoint
    try:
        req = urllib.request.Request(f"{base}/api/v1/videos/{video_id}", headers={"User-Agent": USER_AGENT})
        with urlopen_with_fallback(req, timeout=12) as resp:
            data = json.loads(resp.read().decode("utf-8", "replace"))
        fmts = (data.get("adaptiveFormats") if isinstance(data, dict) else None) or []
        audio_fmts = [f for f in fmts if isinstance(f, dict) and f.get("url") and "audio/" in (f.get("type") or "").lower()]
        best = max(
            audio_fmts,
            key=lambda f: (1 if "audio/mp4" in (f.get("type") or "").lower() else 0, int(f.get("bitrate") or 0)),
            default=None,
        )
        if best:
            mime = (best.get("type") or "").lower()
            ext = "m4a" if "mp4" in mime else ("opus" if "opus" in mime else "webm")
            return best["url"], ext
    except Exception:
        pass
    return "", ""


def piped_download_audio(video_id, out_dir, stem, final, audio_format, quality="0"):
    stream_url, native_ext = _piped_audio_stream_url(video_id)
    if not stream_url:
        return False, "Could not obtain Piped/Invidious audio stream"
    tmp_file = os.path.join(out_dir, f".{stem}.piped.{native_ext}")
    try:
        req = urllib.request.Request(stream_url, headers={"User-Agent": USER_AGENT})
        with urlopen_with_fallback(req, timeout=60) as resp, open(tmp_file, "wb") as out:
            shutil.copyfileobj(resp, out)
        if audio_format == "original":
            dest = os.path.join(out_dir, f"{stem}.{native_ext}")
            shutil.move(tmp_file, dest)
            return True, dest
        if convert_audio_ffmpeg(tmp_file, final, audio_format, quality):
            return True, final
        return False, f"Could not convert Piped audio to {audio_format}"
    except Exception as exc:
        return False, str(exc)
    finally:
        if os.path.exists(tmp_file):
            try:
                os.remove(tmp_file)
            except OSError:
                pass


def find_candidates(track):
    """Search YouTube Music's Songs section first, then unfiltered YTM and plain YouTube."""
    lead = (track.get("artist") or "").split(",")[0].strip()
    raw_title = (track.get("title") or "").strip()
    title = _search_title(raw_title) or raw_title
    album = (track.get("album") or "").strip()
    isrc = (track.get("isrc") or "").strip()
    query = f"{lead} - {title}".strip(" -")
    found = []
    ytm_ids = set()

    if isrc:
        _search_ytm(isrc, found, ytm_ids, songs_only=True)
    if len(found) < 2:
        _search_ytm(query, found, ytm_ids, songs_only=True)
    if len(found) < 2 and album and clean_text(album) not in clean_text(query):
        album_query = f"{lead} {title} {album}".strip()
        _search_ytm(album_query, found, ytm_ids, songs_only=True)
    if len(found) < 2:
        _search_ytm(query, found, ytm_ids, songs_only=False)
    if len(found) < 2:
        for alt in _expand_romanization_queries(title, max_variants=1):
            alt_query = f"{lead} - {alt}".strip(" -")
            _search_ytm(alt_query, found, ytm_ids, songs_only=True)

    if len(found) < 2:
        yt_query = f"{title} {album} {lead}".strip() if album else query
        result = run_ytdlp(["--flat-playlist", "--dump-single-json", "ytsearch4:" + yt_query], timeout=60)
        if result.returncode == 0 and result.stdout.strip():
            try:
                entries = json.loads(result.stdout).get("entries") or []
                for entry in iter_entries(entries):
                    identifier = entry.get("id")
                    if identifier:
                        url = "https://www.youtube.com/watch?v=" + identifier
                        if url not in found:
                            found.append(url)
            except json.JSONDecodeError:
                pass

    if not found and _piped_base_url():
        for u in _piped_search(query, limit=4):
            if u not in found:
                found.append(u)
    if not found:
        result = run_ytdlp(["--flat-playlist", "--dump-single-json", "scsearch4:" + query], timeout=60)
        if result.returncode == 0 and result.stdout.strip():
            try:
                entries = json.loads(result.stdout).get("entries") or []
                for entry in iter_entries(entries):
                    sc_url = (entry.get("webpage_url") or entry.get("url") or "").strip()
                    if sc_url.startswith("http") and sc_url not in found:
                        found.append(sc_url)
            except json.JSONDecodeError:
                pass
    return query, found[:5], ytm_ids


def find_second_opinion_candidates(track, seen_urls):
    """Run broader YTM/YouTube queries when initial candidates only yield low confidence."""
    artists = [p.strip() for p in (track.get("artist") or "").split(",") if p.strip()]
    lead = artists[0] if artists else ""
    raw_title = (track.get("title") or "").strip()
    title = _search_title(raw_title) or raw_title
    album = (track.get("album") or "").strip()
    extra = []
    ytm_ids = set()

    if len(artists) > 1:
        _search_ytm(f"{title} {artists[1]}".strip(), extra, ytm_ids, songs_only=True)
    if album:
        _search_ytm(f"{title} {album}".strip(), extra, ytm_ids, songs_only=True)
    _search_ytm(f"{title} {lead} audio".strip(), extra, ytm_ids, songs_only=False)
    if len(extra) < 2:
        yt_query = f"{title} {album} {lead} audio".strip()
        result = run_ytdlp(["--flat-playlist", "--dump-single-json", "ytsearch4:" + yt_query], timeout=60)
        if result.returncode == 0 and result.stdout.strip():
            try:
                entries = json.loads(result.stdout).get("entries") or []
                for entry in iter_entries(entries):
                    identifier = entry.get("id")
                    if identifier:
                        url = "https://www.youtube.com/watch?v=" + identifier
                        if url not in extra:
                            extra.append(url)
            except json.JSONDecodeError:
                pass
    new_urls = [u for u in extra if u not in seen_urls]
    return new_urls[:4], ytm_ids


def candidate_urls(track):
    query, urls, _ = find_candidates(track)
    return query, urls


def _fuzzy_ratio(a, b):
    if not a or not b:
        return 0.0
    return difflib.SequenceMatcher(None, a, b).ratio()


def _token_sort_ratio(a, b):
    if not a or not b:
        return 0.0
    sa = " ".join(sorted(a.split()))
    sb = " ".join(sorted(b.split()))
    return max(_fuzzy_ratio(a, b), _fuzzy_ratio(sa, sb))


def _duration_limit(target):
    if target <= 0:
        return 10.0
    if target < 65:
        return max(5.0, target * 0.15)
    return max(10.0, target * 0.04)


def _has_disallowed_variant(title, cand_title):
    return any(pat.search(cand_title) for pat in BAD_WORD_PATTERNS) and not any(
        pat.search(title) for pat in ALLOWED_WORD_PATTERNS
    )


def _single_artist_matches(a, cand_title, cand_channel, cand_artist, cand_desc="", split_cands=(), cand_tokens=None):
    if (
        a in cand_artist
        or a in cand_title
        or a in cand_channel
        or (cand_desc and a in cand_desc)
        or _fuzzy_ratio(a, cand_artist) >= 0.85
        or _fuzzy_ratio(a, cand_channel) >= 0.85
    ):
        return True
    pa = _phonetic_artist(a)
    if pa and pa in _phonetic_artist(cand_title):
        return True
    for ca in split_cands:
        if _fuzzy_ratio(a, ca) >= 0.82 or (pa and _fuzzy_ratio(pa, _phonetic_artist(ca)) >= 0.82):
            return True
    parts = a.split()
    if len(parts) >= 2 and len(parts[0]) >= 6 and parts[0] in split_cands:
        return True
    a_tokens = set(a.split())
    if cand_tokens:
        if len(a_tokens) >= 3:
            shared = len(a_tokens & cand_tokens)
            if shared >= 2 and shared / len(a_tokens) >= 0.5:
                return True
        parts = a.split()
        if len(parts) >= 2:
            initials = "".join(p[0] for p in parts if p)
            if len(initials) >= 3 and initials in cand_tokens:
                return True
    return False


def _candidate_artist_parts(candidate):
    raw_artist = candidate.get("artist") or ""
    raw_channel = candidate.get("channel") or ""
    split_cands = [clean_text(p) for p in re.split(r"[,&/]", f"{raw_artist},{raw_channel}") if clean_text(p)]
    cand_tokens = set((clean_text(raw_artist) + " " + clean_text(raw_channel)).split())
    return split_cands, cand_tokens


def _any_artist_matches(artists, candidate, official=False):
    if not artists:
        return True
    cand_title = clean_text(candidate.get("title") or "")
    cand_channel = clean_text(candidate.get("channel") or "")
    cand_artist = clean_text(candidate.get("artist") or "")
    cand_desc = clean_text((candidate.get("description") or "").lower()) if official else ""
    split_cands, cand_tokens = _candidate_artist_parts(candidate)
    for a in artists:
        if _single_artist_matches(a, cand_title, cand_channel, cand_artist, cand_desc, split_cands, cand_tokens):
            return True
    return False


def _detect_languages(text):
    cleaned = clean_text(text or "")
    return {lang for lang, pat in LANGUAGE_PATTERNS.items() if pat.search(cleaned)}


def _language_mismatch(track, candidate):
    src_langs = _detect_languages((track.get("title") or "") + " " + (track.get("album") or ""))
    cand_langs = _detect_languages((candidate.get("title") or "") + " " + (candidate.get("album") or ""))
    if not src_langs or not cand_langs:
        return False, False
    if cand_langs - src_langs:
        return True, False
    return False, bool(src_langs & cand_langs)


def score_candidate(track, candidate):
    """Score a YouTube result against Spotify's title, artist, album and duration."""
    title = clean_text(track.get("title") or "")
    artists = [a for a in (clean_text(p) for p in (track.get("artist") or "").split(",")) if a]
    album = clean_text(track.get("album") or "")
    cand_title = clean_text(candidate.get("title") or "")
    cand_channel = clean_text(candidate.get("channel") or "")
    cand_artist = clean_text(candidate.get("artist") or "")
    cand_album = clean_text(candidate.get("album") or "")
    description = (candidate.get("description") or "").lower()
    cand_desc_clean = clean_text(description)

    target = (track.get("duration_ms") or 0) / 1000.0
    duration = candidate.get("duration") or 0
    diff = abs(duration - target) if (target > 0 and duration) else (999 if target > 0 else 0)

    # Hard-filter hour-long compilations/loops when looking for a normal track.
    if target > 0 and target < 1800 and duration > 3600:
        return -999.0, diff

    t_tokens = set(title.split())
    c_tokens = set(cand_title.split())
    recall = len(t_tokens & c_tokens) / max(1, len(t_tokens))
    jaccard = len(t_tokens & c_tokens) / max(1, len(t_tokens | c_tokens))
    overlap = 0.65 * recall + 0.35 * jaccard

    p_title = _phonetic_romanize(title)
    p_cand = _phonetic_romanize(cand_title)
    pt_tokens = set(p_title.split())
    pc_tokens = set(p_cand.split())
    p_recall = len(pt_tokens & pc_tokens) / max(1, len(pt_tokens))
    p_jaccard = len(pt_tokens & pc_tokens) / max(1, len(pt_tokens | pc_tokens))
    p_overlap = 0.65 * p_recall + 0.35 * p_jaccard
    eff_overlap = max(overlap, 0.95 * p_overlap)

    # Hard-filter candidates with zero title overlap and low fuzzy similarity.
    if (
        t_tokens
        and recall == 0
        and p_recall == 0
        and _token_sort_ratio(title, cand_title) < 0.45
        and _token_sort_ratio(p_title, p_cand) < 0.60
    ):
        return -999.0, diff

    bad = _has_disallowed_variant(title, cand_title)
    official = (
        bool(candidate.get("jiosaavn_enc") or candidate.get("deezer_id"))
        or "topic" in cand_channel
        or "provided to youtube" in description
        or "auto-generated by youtube" in description
    )

    score = 60 * eff_overlap
    if title and title in cand_title:
        score += 25
    elif p_title and p_title in p_cand:
        score += 20

    split_cands, cand_tokens = _candidate_artist_parts(candidate)

    def _artist_matches(a):
        return _single_artist_matches(
            a, cand_title, cand_channel, cand_artist,
            cand_desc_clean if official else "", split_cands, cand_tokens,
        )

    if artists:
        main_hit = _artist_matches(artists[0])
        extra_hits = sum(1 for a in artists[1:] if _artist_matches(a))
        if not main_hit and extra_hits == 0:
            score -= 25
        elif len(artists) == 1:
            if main_hit:
                score += 24
        else:
            if main_hit:
                score += 16
                score += 8 * (extra_hits / len(artists[1:]))
            elif official and extra_hits > 0:
                score += 18 + 6 * (extra_hits / len(artists[1:]))
            else:
                score += 8 * (extra_hits / len(artists[1:]))

    if candidate.get("from_ytm") or candidate.get("jiosaavn_enc") or candidate.get("deezer_id"):
        score += 20
    if official:
        score += 22
    if album:
        if cand_album:
            if album in cand_album or cand_album in album or _fuzzy_ratio(album, cand_album) >= 0.80:
                score += 12
            else:
                score -= 15
        elif album in cand_title or album in cand_desc_clean:
            score += 8
    if "official audio" in cand_title:
        score += 6
    lang_mismatch, lang_match = _language_mismatch(track, candidate)
    if lang_mismatch:
        score -= 45
    elif lang_match:
        score += 12
    if bad:
        score -= 70

    if target > 0:
        dur_limit = _duration_limit(target)
        if diff <= 3:
            score += 25
        elif diff <= 6:
            score += 14
        excess = max(0.0, diff - 3.0)
        quad_pen = ((excess * excess) / max(30.0, target)) * 45.0
        score -= min(95.0, excess * 3.5 + quad_pen)
        if diff > dur_limit:
            score -= 35
        if diff > dur_limit * 2:
            score -= 30
    return score, diff


def fetch_candidate_metadata(urls, ytm_ids=None):
    if not urls:
        return []
    ytm_ids = ytm_ids or set()
    result = run_ytdlp(["--skip-download", "--dump-json", "--ignore-errors", *urls], timeout=180)
    candidates = []
    for line in result.stdout.splitlines():
        line = line.strip()
        if not line.startswith("{"):
            continue
        try:
            data = json.loads(line)
            if data.get("_type") == "video" or data.get("duration") is not None:
                if data.get("id") in ytm_ids:
                    data["from_ytm"] = True
                candidates.append(data)
        except json.JSONDecodeError:
            continue
    return candidates


DEFAULT_TEMPLATE = "{index} - {artist} - {title}"


def track_output_path(track, out_dir, audio_format, template=DEFAULT_TEMPLATE):
    lead = (track.get("artist") or "").split(",")[0].strip() or "Unknown"
    index = int(track.get("index") or 1)
    disc = int(track.get("disc") or 1)
    title = sanitize_filename(track.get("title") or "")
    artist = sanitize_filename(lead)
    album = sanitize_filename(track.get("album") or "Unknown Album")
    year = sanitize_filename(((track.get("date") or "")[:4] or "Unknown"), max_length=16)
    raw_tpl = (template or DEFAULT_TEMPLATE).replace("\\", "/")
    parts = []
    for raw_part in raw_tpl.split("/"):
        raw_part = raw_part.strip()
        if not raw_part or raw_part in (".", ".."):
            continue
        formatted = raw_part.format(
            index=f"{index:02d}",
            disc=f"{disc:02d}",
            artist=artist,
            title=title,
            album=album,
            year=year,
        )
        cleaned = sanitize_filename(formatted, max_length=120 if parts else 160)
        if cleaned and cleaned not in (".", ".."):
            parts.append(cleaned)
    if not parts:
        parts = [sanitize_filename(f"{index:02d} - {artist} - {title}", max_length=160)]
    stem = "/".join(parts)
    return stem, os.path.join(out_dir, *parts) + "." + audio_format


def fetch_cover_art(cover_url, tmp_dir, max_size=0, filename="cover.jpg"):
    if not cover_url:
        return None
    try:
        request = urllib.request.Request(cover_url, headers={"User-Agent": USER_AGENT})
        with urlopen_with_fallback(request, timeout=10) as response:
            data = response.read()
        if not data:
            return None
        path = os.path.join(tmp_dir, filename)
        if audio_format == "original":
            target_path = os.path.splitext(final_path)[0] + raw_ext
            os.replace(raw_path, target_path)
            return True, ""
        ffmpeg = shutil.which("ffmpeg")
        if data[:3] == b"\xff\xd8\xff" and not max_size:
            with open(path, "wb") as f:
                f.write(data)
            return path
        raw_path = os.path.join(tmp_dir, f"{filename}.raw")
        with open(raw_path, "wb") as f:
            f.write(data)
        if ffmpeg:
            cmd = [ffmpeg, "-y", "-v", "error", "-i", raw_path]
            if max_size and int(max_size) > 0:
                n = int(max_size)
                cmd += ["-vf", f"scale='min({n},iw)':'min({n},ih)':force_original_aspect_ratio=decrease"]
            cmd += ["-frames:v", "1", path]
            res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=15)
            if res.returncode == 0 and os.path.exists(path):
                return path
        if data[:3] == b"\xff\xd8\xff":
            with open(path, "wb") as f:
                f.write(data)
            return path
        return None
    except Exception:
        return None


_mb_lock = threading.Lock()
_mb_last = 0.0


def enrich_track_musicbrainz(track):
    """Fill missing album, date, and genre tags from MusicBrainz when enabled."""
    if track.get("album") and track.get("date") and track.get("genre"):
        return track
    title = (track.get("title") or "").strip()
    artist = (track.get("artist") or "").split(",")[0].strip()
    if not title:
        return track
    parts = [f'recording:"{title}"']
    if artist:
        parts.append(f'artist:"{artist}"')
    q = " AND ".join(parts)
    url = "https://musicbrainz.org/ws/2/recording/?" + urllib.parse.urlencode({"query": q, "fmt": "json", "limit": "1"})
    global _mb_last
    with _mb_lock:
        wait = 1.05 - (time.monotonic() - _mb_last)
        if wait > 0:
            time.sleep(wait)
        _mb_last = time.monotonic()
    try:
        req = urllib.request.Request(
            url,
            headers={"User-Agent": "TrackDrop/0.8.0 (https://github.com/gskumar-lab/track-drop)"},
        )
        with urlopen_with_fallback(req, timeout=10) as resp:
            data = json.loads(resp.read().decode("utf-8", "replace"))
        recs = data.get("recordings") or []
        if not recs:
            return track
        rec = recs[0]
        enriched = dict(track)
        releases = rec.get("releases") or []
        if releases:
            if not enriched.get("album") and releases[0].get("title"):
                enriched["album"] = releases[0]["title"].strip()
            if not enriched.get("date") and releases[0].get("date"):
                enriched["date"] = str(releases[0]["date"])[:10]
        tags = rec.get("tags") or []
        if not enriched.get("genre") and tags:
            top_tag = max(tags, key=lambda t: int(t.get("count") or 0))
            if top_tag.get("name"):
                enriched["genre"] = str(top_tag["name"]).strip().title()
        return enriched
    except Exception:
        return track


def vorbis_picture_block(cover_path):
    with open(cover_path, "rb") as f:
        img = f.read()
    mime = b"image/jpeg"
    header = struct.pack(">II", 3, len(mime)) + mime + struct.pack(">IIIIII", 0, 0, 0, 0, 0, len(img))
    return base64.b64encode(header + img).decode("ascii")


def embed_metadata_ffmpeg(audio_path, track, audio_format, cover_path=None, lyrics_text=""):
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg or not os.path.exists(audio_path):
        return False
    base, ext = os.path.splitext(audio_path)
    tmp_out = f"{base}.tagged{ext}"
    cmd = [ffmpeg, "-y", "-v", "error", "-i", audio_path]
    is_opus = audio_format == "opus"
    attach_stream = bool(cover_path and os.path.exists(cover_path) and not is_opus)
    if attach_stream:
        cmd += ["-i", cover_path, "-map", "0:a", "-map", "1:v", "-c", "copy", "-disposition:v", "attached_pic"]
    else:
        cmd += ["-map", "0:a", "-c", "copy"]

    if track.get("title"):
        cmd += ["-metadata", f"title={track['title']}"]
    if track.get("artist"):
        cmd += ["-metadata", f"artist={track['artist']}"]
    alb_artist = (track.get("album_artist") or (track.get("artist") or "").split(",")[0]).strip()
    if alb_artist:
        cmd += ["-metadata", f"album_artist={alb_artist}"]
    if track.get("index"):
        cmd += ["-metadata", f"track={track['index']}"]
    if track.get("disc"):
        cmd += ["-metadata", f"disc={track['disc']}"]
    if track.get("album"):
        cmd += ["-metadata", f"album={track['album']}"]
    if track.get("date"):
        cmd += ["-metadata", f"date={track['date']}"]
    if track.get("genre"):
        cmd += ["-metadata", f"genre={track['genre']}"]
    if lyrics_text:
        cmd += ["-metadata", f"lyrics={lyrics_text}"]
    if is_opus and cover_path and os.path.exists(cover_path):
        cmd += ["-metadata", f"metadata_block_picture={vorbis_picture_block(cover_path)}"]
    if audio_format == "mp3":
        cmd += ["-id3v2_version", "3"]

    cmd.append(tmp_out)
    try:
        result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)
        if result.returncode == 0 and os.path.exists(tmp_out):
            os.replace(tmp_out, audio_path)
            return True
    except Exception:
        pass
    if os.path.exists(tmp_out):
        os.remove(tmp_out)
    return False


def normalize_loudness_ffmpeg(audio_path, audio_format, quality="0"):
    """Normalize track loudness to -14 LUFS using ffmpeg's loudnorm filter."""
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg or not os.path.exists(audio_path):
        return False
    codec_map = {
        "m4a": ["-c:a", "aac"],
        "mp3": ["-c:a", "libmp3lame"],
        "opus": ["-c:a", "libopus"],
        "flac": ["-c:a", "flac"],
        "ogg": ["-c:a", "libvorbis"],
    }
    if audio_format not in codec_map:
        return False
    base, ext = os.path.splitext(audio_path)
    tmp_out = f"{base}.norm{ext}"
    cmd = [ffmpeg, "-y", "-v", "error", "-i", audio_path, "-vn", "-af", "loudnorm=I=-14:TP=-1.5:LRA=11", *codec_map[audio_format]]
    if audio_format not in ("flac",):
        if quality and quality != "0":
            cmd += ["-b:a", quality]
        else:
            cmd += ["-q:a", "0"]
    cmd.append(tmp_out)
    try:
        res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=180)
        if res.returncode == 0 and os.path.exists(tmp_out):
            os.replace(tmp_out, audio_path)
            return True
    except Exception:
        pass
    if os.path.exists(tmp_out):
        os.remove(tmp_out)
    return False


def _lyrics_match_ok(track, data):
    want_title = clean_text(track.get("title") or "")
    want_artist = clean_text((track.get("artist") or "").split(",")[0])
    got_title = clean_text(data.get("trackName") or "")
    got_artist = clean_text(data.get("artistName") or "")
    if got_title and want_title:
        if want_title not in got_title and got_title not in want_title and _fuzzy_ratio(want_title, got_title) < 0.75:
            return False
    if got_artist and want_artist:
        if want_artist not in got_artist and got_artist not in want_artist and _fuzzy_ratio(want_artist, got_artist) < 0.70:
            return False
    return True


def fetch_and_save_lyrics(track, audio_path, write_lrc=True):
    title = (track.get("title") or "").strip()
    artist = (track.get("artist") or "").split(",")[0].strip()
    if not title or not artist:
        return ""
    params = {"track_name": title, "artist_name": artist}
    if track.get("album"):
        params["album_name"] = track["album"]
    if track.get("duration_ms"):
        params["duration"] = str(int(track["duration_ms"] / 1000))
    url = "https://lrclib.net/api/get?" + urllib.parse.urlencode(params)
    try:
        req = urllib.request.Request(url, headers={"User-Agent": "TrackDrop/0.1"})
        with urlopen_with_fallback(req, timeout=10) as resp:
            data = json.loads(resp.read().decode("utf-8", "replace"))
        if not _lyrics_match_ok(track, data):
            return ""
        lyrics = (data.get("syncedLyrics") or data.get("plainLyrics") or "").strip()
        if not lyrics:
            return ""
        if write_lrc:
            lrc_path = os.path.splitext(audio_path)[0] + ".lrc"
            with open(lrc_path, "w", encoding="utf-8") as f:
                f.write(lyrics + "\n")
        return (data.get("plainLyrics") or lyrics).strip()
    except Exception:
        return ""


def convert_audio_ffmpeg(src_path, dst_path, audio_format, quality="0"):
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg or not os.path.exists(src_path):
        return False
    codec_map = {
        "m4a": ["-c:a", "aac"],
        "mp3": ["-c:a", "libmp3lame"],
        "opus": ["-c:a", "libopus"],
    }
    cmd = [ffmpeg, "-y", "-v", "error", "-i", src_path, "-vn", *codec_map.get(audio_format, [])]
    if quality and quality != "0":
        cmd += ["-b:a", quality]
    else:
        cmd += ["-q:a", "0"]
    cmd.append(dst_path)
    try:
        res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=120)
        return res.returncode == 0 and os.path.exists(dst_path)
    except Exception:
        return False


def trim_silence_ffmpeg(audio_path, audio_format, quality="0"):
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg or not os.path.exists(audio_path):
        return False
    codec_map = {
        "m4a": ["-c:a", "aac"],
        "mp3": ["-c:a", "libmp3lame"],
        "opus": ["-c:a", "libopus"],
    }
    base, ext = os.path.splitext(audio_path)
    tmp_out = f"{base}.trimmed{ext}"
    af = (
        "silenceremove=start_periods=1:start_silence=0.1:start_threshold=-50dB,"
        "areverse,"
        "silenceremove=start_periods=1:start_silence=0.1:start_threshold=-50dB,"
        "areverse"
    )
    cmd = [ffmpeg, "-y", "-v", "error", "-i", audio_path, "-vn", "-af", af, *codec_map.get(audio_format, [])]
    if quality and quality != "0":
        cmd += ["-b:a", quality]
    else:
        cmd += ["-q:a", "0"]
    cmd.append(tmp_out)
    try:
        res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=120)
        if res.returncode == 0 and os.path.exists(tmp_out):
            os.replace(tmp_out, audio_path)
            return True
    except Exception:
        pass
    if os.path.exists(tmp_out):
        os.remove(tmp_out)
    return False


def normalize_loudness_ffmpeg(audio_path, audio_format, quality="0"):
    """Normalize track loudness to -14 LUFS using ffmpeg's loudnorm filter."""
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg or not os.path.exists(audio_path):
        return False
    codec_map = {
        "m4a": ["-c:a", "aac"],
        "mp3": ["-c:a", "libmp3lame"],
        "opus": ["-c:a", "libopus"],
        "flac": ["-c:a", "flac"],
        "ogg": ["-c:a", "libvorbis"],
    }
    if audio_format not in codec_map:
        return False
    base, ext = os.path.splitext(audio_path)
    tmp_out = f"{base}.norm{ext}"
    cmd = [ffmpeg, "-y", "-v", "error", "-i", audio_path, "-vn", "-af", "loudnorm=I=-14:TP=-1.5:LRA=11", *codec_map[audio_format]]
    if audio_format not in ("flac",):
        if quality and quality != "0":
            cmd += ["-b:a", quality]
        else:
            cmd += ["-q:a", "0"]
    cmd.append(tmp_out)
    try:
        res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=180)
        if res.returncode == 0 and os.path.exists(tmp_out):
            os.replace(tmp_out, audio_path)
            return True
    except Exception:
        pass
    if os.path.exists(tmp_out):
        os.remove(tmp_out)
    return False


def jiosaavn_download_audio(match, final, audio_format, quality="0"):
    enc = (match.get("jiosaavn_enc") or "").strip()
    if not enc:
        return False, "Missing JioSaavn stream token"
    stream_url = jiosaavn_stream_url(enc, high_bitrate=bool(match.get("jiosaavn_320", True)))
    if not stream_url:
        return False, "Could not obtain JioSaavn audio URL"
    tmp_mp4 = os.path.splitext(final)[0] + ".jiosaavn.mp4"
    try:
        req = urllib.request.Request(
            stream_url,
            headers={"User-Agent": USER_AGENT, "Referer": "https://www.jiosaavn.com/"},
        )
        with urlopen_with_fallback(req, timeout=60) as resp, open(tmp_mp4, "wb") as out:
            shutil.copyfileobj(resp, out)
        if audio_format == "m4a" and (not quality or quality == "0"):
            ffmpeg = shutil.which("ffmpeg")
            if ffmpeg:
                res = subprocess.run(
                    [ffmpeg, "-y", "-v", "error", "-i", tmp_mp4, "-vn", "-c:a", "copy", final],
                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60,
                )
                if res.returncode == 0 and os.path.exists(final):
                    return True, ""
        if convert_audio_ffmpeg(tmp_mp4, final, audio_format, quality):
            return True, ""
        return False, f"Could not convert JioSaavn audio to {audio_format}"
    except Exception as exc:
        return False, str(exc)
    finally:
        if os.path.exists(tmp_mp4):
            try:
                os.remove(tmp_mp4)
            except OSError:
                pass


def podcast_download_audio(track, match, final, audio_format, quality="0"):
    url = (match.get("url") or track.get("directUrl") or "").strip()
    if not url:
        return False, "Missing podcast audio URL"
    part = final + ".part"
    try:
        existing = os.path.getsize(part) if os.path.exists(part) else 0
        headers = {"User-Agent": USER_AGENT}
        if existing > 0:
            headers["Range"] = f"bytes={existing}-"
        req = urllib.request.Request(url, headers=headers)
        try:
            resp = urlopen_with_fallback(req, timeout=60)
        except urllib.error.HTTPError as exc:
            if exc.code == 416 and existing > 0:
                resp = None
            else:
                raise
        if resp is not None:
            with resp:
                status = getattr(resp, "status", 200)
                mode = "ab" if (status == 206 and existing > 0) else "wb"
                total = int(resp.headers.get("Content-Length") or 0) + (existing if mode == "ab" else 0)
                done_bytes = existing if mode == "ab" else 0
                last_pct = -1
                with open(part, mode) as out:
                    while True:
                        chunk = resp.read(65536)
                        if not chunk:
                            break
                        out.write(chunk)
                        done_bytes += len(chunk)
                        if total > 0:
                            pct = min(99, int(done_bytes * 100 / total))
                            if pct >= last_pct + 5:
                                last_pct = pct
                                emit({"type": "progress", "index": track["index"], "percent": pct})
        url_ext = os.path.splitext(urllib.parse.urlparse(url).path)[1].lower().lstrip(".")
        if audio_format == "original" or ((not quality or quality == "0") and url_ext == audio_format):
            os.replace(part, final)
            return True, ""
        if convert_audio_ffmpeg(part, final, audio_format, quality):
            if os.path.exists(part):
                os.remove(part)
            return True, ""
        return False, f"Could not convert podcast audio to {audio_format}"
    except Exception as exc:
        return False, str(exc)


def _find_existing_original(out_dir, stem):
    base_dir = os.path.dirname(os.path.join(out_dir, stem))
    prefix = os.path.basename(stem) + "."
    if not os.path.isdir(base_dir):
        return ""
    for ext in ("m4a", "mp3", "opus", "ogg", "flac", "aac", "wav", "webm"):
        cand = os.path.join(base_dir, prefix + ext)
        if os.path.exists(cand):
            return cand
    return ""


def _tag_and_finish(track, final, audio_format, quality, cover_path, embed_art, save_lyrics, embed_lyrics, trim_silence):
    actual_fmt = os.path.splitext(final)[1].lstrip(".").lower() or audio_format
    emit({"type": "progress", "index": track["index"], "percent": 100})
    if trim_silence and actual_fmt in ("m4a", "mp3", "opus"):
        trim_silence_ffmpeg(final, actual_fmt, quality)
    if os.environ.get("TRACKDROP_NORMALIZE") == "1" and actual_fmt in ("m4a", "mp3", "opus", "flac", "ogg"):
        normalize_loudness_ffmpeg(final, actual_fmt, quality)
    lyrics_text = (
        fetch_and_save_lyrics(track, final, write_lrc=save_lyrics)
        if (save_lyrics or embed_lyrics) and not track.get("is_podcast")
        else ""
    )
    if actual_fmt in ("m4a", "mp3", "opus", "flac", "ogg"):
        embed_metadata_ffmpeg(
            final, track, actual_fmt,
            cover_path=cover_path if (embed_art and cover_path and actual_fmt in ("m4a", "mp3", "opus")) else None,
            lyrics_text=lyrics_text if embed_lyrics else "",
        )
    return "done", final, ""


def download_track(track, match, out_dir, audio_format, embed_art=True, force=False,
                   cover_path=None, quality="0", template=DEFAULT_TEMPLATE, save_lyrics=False,
                   limit_rate="", sponsorblock=False, trim_silence=False, embed_lyrics=False):
    stem, final = track_output_path(track, out_dir, audio_format, template)
    if audio_format == "original":
        existing = _find_existing_original(out_dir, stem)
        if existing and not force:
            return "skipped", existing, ""
    elif os.path.exists(final) and not force:
        return "skipped", final, ""
    os.makedirs(os.path.dirname(final), exist_ok=True)

    if track.get("is_podcast") or match.get("source") == "Podcast RSS":
        if audio_format == "original":
            url_ext = os.path.splitext(urllib.parse.urlparse(match.get("url") or track.get("directUrl") or "").path)[1].lower().lstrip(".")
            pod_ext = url_ext if url_ext in ("mp3", "m4a", "aac", "ogg", "wav", "opus") else "mp3"
            final = os.path.splitext(final)[0] + "." + pod_ext
        ok, err = podcast_download_audio(track, match, final, "original" if audio_format == "original" else audio_format, quality)
        if not ok:
            return "error", "", err
        return _tag_and_finish(track, final, audio_format, quality, cover_path, embed_art, save_lyrics, embed_lyrics, trim_silence)

    if match.get("deezer_id") and os.environ.get("TRACKDROP_DEEZER_ARL", "").strip():
        if audio_format == "original":
            final_base = os.path.splitext(final)[0]
            ok, err = deezer_download_audio(match, final_base + ".mp3", "original", quality)
            actual = _find_existing_original(out_dir, stem) or (final_base + ".mp3")
            if not ok:
                return "error", "", err
            return _tag_and_finish(track, actual, audio_format, quality, cover_path, embed_art, save_lyrics, embed_lyrics, trim_silence)
        ok, err = deezer_download_audio(match, final, audio_format, quality)
        if not ok:
            return "error", "", err
        return _tag_and_finish(track, final, audio_format, quality, cover_path, embed_art, save_lyrics, embed_lyrics, trim_silence)

    if match.get("jiosaavn_enc") or (match.get("url") or "").startswith("jiosaavn://"):
        if audio_format == "original":
            final = os.path.splitext(final)[0] + ".m4a"
        ok, err = jiosaavn_download_audio(match, final, "m4a" if audio_format == "original" else audio_format, quality)
        if not ok:
            return "error", "", err
        return _tag_and_finish(track, final, audio_format, quality, cover_path, embed_art, save_lyrics, embed_lyrics, trim_silence)

    outtmpl = os.path.join(out_dir, stem + ".%(ext)s")
    yt_fmt = "best" if audio_format == "original" else audio_format
    base_args = [
        "--retries", "3", "--fragment-retries", "3", "--retry-sleep", "http:exp=1:16",
        "-x", "--audio-format", yt_fmt, "--audio-quality", "0" if audio_format == "original" else (quality or "0"),
        "--add-metadata", "--newline",
    ]
    if limit_rate:
        base_args += ["--limit-rate", limit_rate]
    if sponsorblock:
        base_args += ["--sponsorblock-remove", "music_offtopic"]
    ffmpeg = shutil.which("ffmpeg")
    if ffmpeg:
        base_args += ["--ffmpeg-location", ffmpeg]
    if force:
        base_args.append("--force-overwrites")
    use_spotify_cover = bool(embed_art and cover_path and audio_format in ("m4a", "mp3", "opus"))
    if embed_art and not use_spotify_cover:
        base_args += ["--embed-thumbnail", "--convert-thumbnails", "jpg"]

    # YouTube sometimes refuses the first player client with a 403; try the
    # others before giving up on a well-matched video.
    clients = (None, "web_safari", "tv_embedded", "android_vr")
    last_error = ""
    last_code = 1
    for client in clients:
        args = list(base_args)
        if client:
            args += ["--extractor-args", "youtube:player_client=" + client]
        args += ["-o", outtmpl, match["url"]]
        with subprocess.Popen(
            [YTDLP, "--no-warnings", "--no-playlist", "--force-ipv4", *_ytdlp_extra_args(), *args],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            creationflags=_WIN_NO_WINDOW,
        ) as process:
            percent = 0
            for line in process.stdout:
                line = line.rstrip()
                if line.startswith("ERROR:"):
                    last_error = line
                p = PERCENT.search(line)
                if p:
                    value = int(float(p.group(1)))
                    if value >= percent + 5:
                        percent = value
                        emit({"type": "progress", "index": track["index"], "percent": value})
            last_code = process.wait()
        if last_code == 0:
            if percent < 100:
                emit({"type": "progress", "index": track["index"], "percent": 100})
            break
    else:
        vid = _extract_youtube_id(match.get("url") or "")
        if vid and _piped_base_url():
            ok, res_or_err = piped_download_audio(vid, out_dir, stem, final, audio_format, quality)
            if ok:
                return _tag_and_finish(track, res_or_err, audio_format, quality, cover_path, embed_art, save_lyrics, embed_lyrics, trim_silence)
            last_error = f"{last_error}; Piped fallback: {res_or_err}" if last_error else res_or_err
        err_msg = last_error or f"yt-dlp exited with status {last_code}"
        low_err = err_msg.lower()
        if (
            not os.environ.get("TRACKDROP_COOKIES", "").strip()
            and not _piped_base_url()
            and any(k in low_err for k in ("sign in to confirm", "not a bot", "429", "too many requests"))
        ):
            err_msg += " (Tip: set YouTube cookies or a Piped/Invidious URL in Settings)"
        return "error", "", err_msg

    if audio_format == "original":
        found_orig = _find_existing_original(out_dir, stem)
        if not found_orig:
            return "error", "", "Download finished but no audio file was written"
        return _tag_and_finish(track, found_orig, audio_format, quality, cover_path, embed_art, save_lyrics, embed_lyrics, trim_silence)

    if not os.path.exists(final):
        found_alt = _find_existing_original(out_dir, stem)
        if found_alt:
            if convert_audio_ffmpeg(found_alt, final, audio_format, quality):
                try:
                    os.remove(found_alt)
                except OSError:
                    pass
            else:
                return "error", "", f"Could not convert audio to {audio_format}"
        else:
            return "error", "", "Download finished but no audio file was written"
    return _tag_and_finish(track, final, audio_format, quality, cover_path, embed_art, save_lyrics, embed_lyrics, trim_silence)


def _has_full_title_coverage(track_title, cand_title):
    """Return True when every token of track_title appears in cand_title (exact or phonetic)."""
    title = clean_text(_search_title(track_title or "") or (track_title or ""))
    cand = clean_text(cand_title or "")
    if not title or not cand or _has_disallowed_variant(title, cand):
        return False
    if title in cand:
        return True
    p_title = _phonetic_romanize(title)
    p_cand = _phonetic_romanize(cand)
    if p_title and p_title in p_cand:
        return True
    t_tokens = set(title.split())
    c_tokens = set(cand.split())
    if t_tokens and t_tokens <= c_tokens:
        return True
    pt_tokens = set(p_title.split())
    pc_tokens = set(p_cand.split())
    if not pt_tokens or not pc_tokens:
        return False
    return all(
        pt in pc_tokens or any(_fuzzy_ratio(pt, pc) >= 0.80 for pc in pc_tokens)
        for pt in pt_tokens
    )


def ranked_matches(track, candidates):
    title = clean_text(track.get("title") or "")
    artists = [a for a in (clean_text(p) for p in (track.get("artist") or "").split(",")) if a]
    dur_limit = _duration_limit((track.get("duration_ms") or 0) / 1000.0)
    scored = []
    for candidate in candidates:
        score, diff = score_candidate(track, candidate)
        if score <= -500:
            continue
        cand_title = clean_text(candidate.get("title") or "")
        cand_channel = clean_text(candidate.get("channel") or "")
        desc_lower = (candidate.get("description") or "").lower()
        official = (
            bool(candidate.get("jiosaavn_enc") or candidate.get("deezer_id"))
            or "topic" in cand_channel
            or "provided to youtube" in desc_lower
            or "auto-generated by youtube" in desc_lower
        )
        bad = _has_disallowed_variant(title, cand_title)
        artist_miss = bool(artists) and not _any_artist_matches(artists, candidate, official=official)
        lang_mismatch, _ = _language_mismatch(track, candidate)
        cand_url = (candidate.get("webpage_url") or "").strip()
        if not cand_url:
            cand_url = "https://www.youtube.com/watch?v=" + candidate.get("id", "")
        source = (
            "Deezer"
            if candidate.get("deezer_id")
            else (
                "JioSaavn"
                if candidate.get("jiosaavn_enc")
                else ("YouTube Music" if (candidate.get("from_ytm") or "music.youtube.com" in cand_url) else "YouTube")
            )
        )
        entry = {
            "id": candidate.get("id", ""),
            "title": candidate.get("title", ""),
            "channel": candidate.get("channel", "") or candidate.get("uploader", ""),
            "source": source,
            "duration": candidate.get("duration") or 0,
            "url": cand_url,
            "score": round(score, 1),
            "diff": round(diff, 1),
            "confidence": "low" if (bad or artist_miss or lang_mismatch or diff > dur_limit or score < 55) else "good",
        }
        if candidate.get("deezer_id"):
            entry["deezer_id"] = candidate["deezer_id"]
        if candidate.get("jiosaavn_enc"):
            entry["jiosaavn_enc"] = candidate["jiosaavn_enc"]
            entry["jiosaavn_320"] = bool(candidate.get("jiosaavn_320", True))
        scored.append((score, entry))
    if scored and not any(m["confidence"] == "good" for _, m in scored):
        scored.sort(
            key=lambda item: (
                1 if _has_full_title_coverage(track.get("title") or "", item[1].get("title") or "") else 0,
                item[0],
                -item[1]["diff"],
            ),
            reverse=True,
        )
    else:
        scored.sort(key=lambda item: (item[0], -item[1]["diff"]), reverse=True)
    return [match for _, match in scored]


def resolve_jiosaavn_override(url):
    """Resolve a jiosaavn://id or jiosaavn.com song link into a downloadable match dict."""
    raw = (url or "").strip()
    if raw.startswith("jiosaavn://"):
        sid = raw[len("jiosaavn://"):].strip()
        if not sid:
            return None
        data = _jiosaavn_api("song.getDetails", {"pids": sid})
        songs = data.get("songs") if isinstance(data, dict) else None
        song = songs[0] if isinstance(songs, list) and songs else (data.get(sid) if isinstance(data, dict) else None)
        if not isinstance(song, dict):
            return None
        tr = _jiosaavn_song_to_track(song, 1)
    elif is_jiosaavn_url(raw):
        parsed = fetch_jiosaavn(raw)
        tr = parsed["tracks"][0] if parsed.get("tracks") else None
    else:
        return None
    if not tr or not tr.get("jiosaavn_enc"):
        return None
    return {
        "id": (tr.get("uri") or "").split(":")[-1],
        "title": tr.get("title", ""),
        "channel": "JioSaavn",
        "source": "JioSaavn",
        "duration": int((tr.get("duration_ms") or 0) / 1000),
        "url": tr.get("directUrl") or raw,
        "jiosaavn_enc": tr["jiosaavn_enc"],
        "jiosaavn_320": bool(tr.get("jiosaavn_320", True)),
        "score": 100.0,
        "diff": 0.0,
        "confidence": "good",
    }


def resolve_deezer_override(url):
    """Resolve a deezer.com/track/... link into a downloadable match dict."""
    match = DEEZER_PATTERN.search((url or "").strip())
    if not match or match.group(1).lower() != "track":
        return None
    tid = match.group(2)
    song = _deezer_api(f"track/{tid}")
    if not isinstance(song, dict) or not song.get("id"):
        return None
    tr = _deezer_song_to_track(song, 1)
    return {
        "id": tid,
        "title": tr.get("title", ""),
        "channel": "Deezer",
        "source": "Deezer",
        "duration": int((tr.get("duration_ms") or 0) / 1000),
        "url": f"https://www.deezer.com/track/{tid}",
        "deezer_id": tid,
        "score": 100.0,
        "diff": 0.0,
        "confidence": "good",
    }


def _merge_multi_source_candidates(yt_matches, js_matches, prefer_jiosaavn=True, limit=12, track=None):
    """Combine ranked YouTube and JioSaavn candidates, keeping top picks from both sources."""
    yt_top = list(yt_matches[:6])
    js_top = list(js_matches[:6])
    combined = (js_top + yt_top) if prefer_jiosaavn else (yt_top + js_top)
    seen = set()
    unique = []
    for item in combined:
        key = (item.get("source", ""), item.get("id", "") or item.get("url", ""))
        if key in seen:
            continue
        seen.add(key)
        unique.append(item)
    all_low = bool(track) and not any(m.get("confidence") == "good" for m in unique)
    track_title = (track.get("title") or "") if track else ""
    unique.sort(
        key=lambda m: (
            1 if m.get("confidence") == "good" else 0,
            1 if (all_low and _has_full_title_coverage(track_title, m.get("title") or "")) else 0,
            m.get("score", 0)
            + (5.0 if (prefer_jiosaavn and m.get("source") == "JioSaavn" and m.get("confidence") == "good") else 0.0),
            -(m.get("diff", 0)),
        ),
        reverse=True,
    )
    return unique[:limit]


def find_multi_source_candidates(track, prefer_jiosaavn=True):
    """Search YouTube/YouTube Music and JioSaavn in parallel for the Find matches dialog."""
    def _yt():
        try:
            _, urls, ytm_ids = find_candidates(track)
            cands = fetch_candidate_metadata(urls, ytm_ids=ytm_ids)
            matches = ranked_matches(track, cands)
            if not matches:
                extra_urls, extra_ytm_ids = find_second_opinion_candidates(track, set(urls))
                if extra_urls:
                    extra_cands = fetch_candidate_metadata(extra_urls, ytm_ids=extra_ytm_ids)
                    if extra_cands:
                        matches = ranked_matches(track, cands + extra_cands)
            return matches
        except Exception:
            return []

    def _js():
        return search_jiosaavn_matches(track)

    with concurrent.futures.ThreadPoolExecutor(max_workers=3) as pool:
        yt_fut = pool.submit(_yt)
        js_fut = pool.submit(_js)
        dz_fut = pool.submit(search_deezer_matches, track) if os.environ.get("TRACKDROP_DEEZER_ARL", "").strip() else None
        yt_matches = yt_fut.result()
        js_matches = js_fut.result()
        dz_matches = dz_fut.result() if dz_fut else []
    merged_yt_js = _merge_multi_source_candidates(yt_matches, js_matches, prefer_jiosaavn=prefer_jiosaavn, track=track)
    if dz_matches:
        return _merge_multi_source_candidates(dz_matches, merged_yt_js, prefer_jiosaavn=False, limit=10)
    return merged_yt_js


def match_track(track, prefer_jiosaavn=True, allow_deezer=True, allow_jiosaavn=True, allow_prematched=True):
    index = track["index"]
    emit({"type": "track", "index": index, "status": "searching"})
    pre = track.get("preMatched") if (allow_prematched and not (track.get("customUrl") or "").strip()) else None
    if isinstance(pre, dict) and pre.get("url"):
        return track, [pre], ""
    if allow_jiosaavn and track.get("jiosaavn_enc"):
        return track, [{
            "id": (track.get("uri") or "").split(":")[-1],
            "title": track.get("title", ""),
            "channel": track.get("artist", "") or "JioSaavn",
            "source": "JioSaavn",
            "duration": int((track.get("duration_ms") or 0) / 1000),
            "url": track.get("directUrl") or track.get("uri") or "jiosaavn://",
            "jiosaavn_enc": track.get("jiosaavn_enc"),
            "jiosaavn_320": bool(track.get("jiosaavn_320", True)),
            "score": 100.0,
            "diff": 0.0,
            "confidence": "good",
        }], ""
    custom_url = (track.get("customUrl") or track.get("directUrl") or "").strip()
    if custom_url:
        if track.get("is_podcast"):
            return track, [{
                "id": "",
                "title": track.get("title", ""),
                "channel": track.get("artist", "") or "Podcast RSS",
                "source": "Podcast RSS",
                "duration": int((track.get("duration_ms") or 0) / 1000),
                "url": custom_url,
                "score": 100.0,
                "diff": 0.0,
                "confidence": "good",
            }], ""
        if custom_url.startswith("jiosaavn://") or is_jiosaavn_url(custom_url):
            try:
                js_match = resolve_jiosaavn_override(custom_url)
                if js_match:
                    return track, [js_match], ""
            except Exception as exc:
                return track, None, f"JioSaavn override failed: {exc}"
            return track, None, f"No JioSaavn match for {custom_url}"
        if is_deezer_url(custom_url) and os.environ.get("TRACKDROP_DEEZER_ARL", "").strip():
            try:
                dz_match = resolve_deezer_override(custom_url)
                if dz_match:
                    return track, [dz_match], ""
            except Exception as exc:
                return track, None, f"Deezer override failed: {exc}"
        if not (track.get("customUrl") or "").strip() and track.get("title") and track.get("artist"):
            return track, [{
                "id": "",
                "title": track.get("title", ""),
                "channel": track.get("artist", ""),
                "source": "YouTube Music" if "music.youtube.com" in custom_url else "YouTube",
                "duration": int((track.get("duration_ms") or 0) / 1000),
                "url": custom_url,
                "score": 100.0,
                "diff": 0.0,
                "confidence": "good",
            }], ""
        try:
            candidates = fetch_candidate_metadata([custom_url])
            if candidates:
                c = candidates[0]
                return track, [{
                    "id": c.get("id", ""),
                    "title": c.get("title", track.get("title", "")),
                    "channel": c.get("channel", ""),
                    "source": "YouTube Music" if "music.youtube.com" in custom_url else "YouTube",
                    "duration": c.get("duration") or 0,
                    "url": custom_url,
                    "score": 100.0,
                    "diff": 0.0,
                    "confidence": "good",
                }], ""
        except Exception:
            pass
        return track, [{
            "id": "",
            "title": track.get("title", ""),
            "channel": track.get("artist", "") or "YouTube",
            "duration": 0,
            "url": custom_url,
            "score": 100.0,
            "diff": 0.0,
            "confidence": "good",
        }], ""
    try:
        if allow_deezer and os.environ.get("TRACKDROP_DEEZER_ARL", "").strip():
            dz_matches = search_deezer_matches(track)
            if dz_matches and dz_matches[0].get("confidence") == "good":
                return track, dz_matches, ""
        js_matches = search_jiosaavn_matches(track) if (prefer_jiosaavn and allow_jiosaavn) else []
        if js_matches and js_matches[0].get("confidence") == "good":
            return track, js_matches, ""
        query, urls, ytm_ids = find_candidates(track)
        candidates = fetch_candidate_metadata(urls, ytm_ids=ytm_ids)
        matches = ranked_matches(track, candidates)
        if not matches or matches[0].get("confidence") == "low":
            extra_urls, extra_ytm_ids = find_second_opinion_candidates(track, set(urls))
            if extra_urls:
                extra_cands = fetch_candidate_metadata(extra_urls, ytm_ids=extra_ytm_ids)
                if extra_cands:
                    matches = ranked_matches(track, candidates + extra_cands)
        if allow_jiosaavn and not prefer_jiosaavn and (not matches or matches[0].get("confidence") == "low"):
            js_fallback = search_jiosaavn_matches(track)
            if js_fallback and (not matches or js_fallback[0]["score"] > matches[0]["score"]):
                matches = js_fallback + matches
        elif js_matches and not matches:
            matches = js_matches
        elif js_matches and matches and matches[0].get("confidence") == "low":
            matches = _merge_multi_source_candidates(matches, js_matches, prefer_jiosaavn=True, track=track)
    except Exception as exc:
        return track, None, str(exc)
    if not matches:
        return track, None, f"No YouTube match for {query}"
    return track, matches, ""


def download_matched_track(track, matches, out_dir, audio_format, embed_art, force,
                           cover_path=None, quality="0", template=DEFAULT_TEMPLATE, save_lyrics=False,
                           limit_rate="", sponsorblock=False, trim_silence=False, embed_lyrics=False,
                           emit_error=True):
    index = track["index"]
    match = matches[0]
    attempts = (
        [m for m in matches[:3] if m.get("confidence") == "good"]
        if match.get("confidence") == "good"
        else matches[:3]
    )
    error, status, filename = "", "error", ""
    for attempt in attempts:
        if attempt is not match:
            emit({"type": "track", "index": index, "status": "matched", "match": attempt})
        try:
            status, filename, error = download_track(
                track, attempt, out_dir, audio_format, embed_art, force,
                cover_path=cover_path, quality=quality, template=template,
                save_lyrics=save_lyrics, limit_rate=limit_rate, sponsorblock=sponsorblock,
                trim_silence=trim_silence, embed_lyrics=embed_lyrics,
            )
        except Exception as exc:
            status, filename, error = "error", "", str(exc)
        if status in ("done", "skipped"):
            match = attempt
            break
    if status == "error" and not (track.get("customUrl") or "").strip():
        if any(a.get("deezer_id") or a.get("jiosaavn_enc") for a in attempts):
            _, yt_fallback, _ = match_track(track, prefer_jiosaavn=False, allow_deezer=False, allow_jiosaavn=False, allow_prematched=False)
            if yt_fallback:
                for attempt in yt_fallback[:2]:
                    emit({"type": "track", "index": index, "status": "matched", "match": attempt})
                    try:
                        status, filename, error = download_track(
                            track, attempt, out_dir, audio_format, embed_art, force,
                            cover_path=cover_path, quality=quality, template=template,
                            save_lyrics=save_lyrics, limit_rate=limit_rate, sponsorblock=sponsorblock,
                            trim_silence=trim_silence, embed_lyrics=embed_lyrics,
                        )
                    except Exception as exc:
                        status, filename, error = "error", "", str(exc)
                    if status in ("done", "skipped"):
                        match = attempt
                        break
    if status != "error" or emit_error:
        emit({
            "type": "track", "index": index, "status": status,
            "file": filename, "error": error, "match": match,
        })
    return index, status, filename


def write_m3u8(out_dir, tracks, files_by_index, title=""):
    name = sanitize_filename(title) if title else "playlist"
    m3u_path = os.path.join(out_dir, f"{name}.m3u8")
    lines = ["#EXTM3U"]
    for track in tracks:
        idx = track["index"]
        filepath = files_by_index.get(idx)
        if not filepath or not os.path.exists(filepath):
            continue
        seconds = int((track.get("duration_ms") or 0) / 1000)
        artist = (track.get("artist") or "").strip()
        track_title = (track.get("title") or "").strip()
        label = f"{artist} - {track_title}".strip(" -")
        lines.append(f"#EXTINF:{seconds},{label}")
        lines.append(os.path.relpath(filepath, out_dir))
    if len(lines) > 1:
        with open(m3u_path, "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
    return m3u_path


def download_all(tracks_path, out_dir, audio_format, limit=0, embed_art=True, force=False,
                 jobs=4, match_jobs=None, use_spotify_cover=True, quality="0",
                 template=DEFAULT_TEMPLATE, m3u8=False, save_lyrics=False, limit_rate="",
                 sponsorblock=False, save_cover=False, trim_silence=False, embed_lyrics=False,
                 match_only=False, prefer_jiosaavn=True, cover_size=0, enrich_metadata=False):
    with open(tracks_path, encoding="utf-8") as f:
        data = json.load(f)
    cover_url = ""
    playlist_title = ""
    entity_type = ""
    if isinstance(data, dict):
        tracks = data["tracks"]
        playlist_title = (data.get("title") or "").strip()
        entity_type = (data.get("type") or "").strip().lower()
        cover_url = (data.get("cover") or "").strip()
        if "use_spotify_cover" in data:
            use_spotify_cover = use_spotify_cover and bool(data.get("use_spotify_cover"))
        if playlist_title and entity_type != "track":
            out_dir = os.path.join(out_dir, sanitize_filename(playlist_title))
    else:
        tracks = data
    if limit > 0:
        tracks = tracks[:limit]
    os.makedirs(out_dir, exist_ok=True)

    counts = {"done": 0, "skipped": 0, "error": 0}
    files_by_index = {}
    tracks_by_index = {t["index"]: t for t in tracks}
    uri_index = load_uri_index(out_dir)
    index_dirty = False
    download_workers = max(1, jobs)
    match_workers = max(1, match_jobs if match_jobs is not None else jobs)
    with tempfile.TemporaryDirectory(prefix="trackdrop-cover-") as cover_dir:
        cover_path = (
            fetch_cover_art(cover_url, cover_dir, max_size=cover_size)
            if (not match_only) and cover_url and ((embed_art and use_spotify_cover) or save_cover)
            else None
        )
        cover_cache = {cover_url: cover_path} if (cover_url and cover_path) else {}
        cover_lock = threading.Lock()

        def _track_cover(tr_obj):
            if not (embed_art and use_spotify_cover):
                return None
            t_cov = (tr_obj.get("cover") or "").strip()
            if not t_cov or t_cov == cover_url:
                return cover_path
            with cover_lock:
                if t_cov in cover_cache:
                    return cover_cache[t_cov] or cover_path
            fname = f"cover_{hashlib.md5(t_cov.encode('utf-8')).hexdigest()[:10]}.jpg"
            fetched = fetch_cover_art(t_cov, cover_dir, max_size=cover_size, filename=fname)
            with cover_lock:
                cover_cache[t_cov] = fetched
            return fetched or cover_path
        if save_cover and cover_path and entity_type != "track":
            try:
                shutil.copy2(cover_path, os.path.join(out_dir, "cover.jpg"))
            except OSError:
                pass
        if not (embed_art and use_spotify_cover):
            cover_path = None
        match_futures = []
        download_futures = {}
        with (
            concurrent.futures.ThreadPoolExecutor(max_workers=match_workers) as match_pool,
            concurrent.futures.ThreadPoolExecutor(max_workers=download_workers) as download_pool,
        ):
            for track in tracks:
                index = track["index"]
                if not match_only:
                    stem, existing = track_output_path(track, out_dir, audio_format, template)
                    if audio_format == "original":
                        existing = _find_existing_original(out_dir, stem)
                    if (not existing or not os.path.exists(existing)) and not force:
                        indexed = find_indexed_file(out_dir, track, uri_index)
                        if indexed:
                            existing = indexed
                    if existing and os.path.exists(existing) and not force:
                        counts["skipped"] += 1
                        files_by_index[index] = existing
                        uri = (track.get("uri") or "").strip()
                        rel = os.path.basename(existing)
                        if uri and uri_index.get(uri) != rel:
                            uri_index[uri] = rel
                            index_dirty = True
                        emit({"type": "track", "index": index, "status": "skipped", "file": existing, "error": ""})
                        continue
                match_futures.append(match_pool.submit(match_track, track, prefer_jiosaavn))

            for future in concurrent.futures.as_completed(match_futures):
                track, matches, error = future.result()
                index = track["index"]
                if not matches:
                    emit({"type": "track", "index": index, "status": "error", "error": error})
                    counts["error"] += 1
                    continue
                emit({"type": "track", "index": index, "status": "matched", "match": matches[0]})
                if match_only:
                    counts["done"] += 1
                    continue
                emit({"type": "track", "index": index, "status": "downloading"})
                if enrich_metadata:
                    track = enrich_track_musicbrainz(track)
                tr_cover = _track_cover(track)
                fut = download_pool.submit(
                    download_matched_track, track, matches, out_dir, audio_format, embed_art,
                    force, tr_cover, quality, template, save_lyrics, limit_rate, sponsorblock,
                    trim_silence, embed_lyrics, False,
                )
                download_futures[fut] = (track, matches)

            failed_jobs = []
            for future in concurrent.futures.as_completed(download_futures):
                track_ref, matches_ref = download_futures[future]
                try:
                    idx, status, filename = future.result()
                except Exception:
                    idx, status, filename = track_ref["index"], "error", ""
                if status == "error":
                    failed_jobs.append((track_ref, matches_ref))
                    continue
                counts[status] += 1
                if idx is not None and status in ("done", "skipped") and filename:
                    files_by_index[idx] = filename
                    uri = (tracks_by_index.get(idx, {}).get("uri") or "").strip()
                    rel = os.path.basename(filename)
                    if uri and uri_index.get(uri) != rel:
                        uri_index[uri] = rel
                        index_dirty = True

            if failed_jobs:
                time.sleep(1.5)
                for track_ref, matches_ref in failed_jobs:
                    emit({"type": "track", "index": track_ref["index"], "status": "downloading"})
                    try:
                        idx, status, filename = download_matched_track(
                            track_ref, matches_ref, out_dir, audio_format, embed_art,
                            force, cover_path, quality, template, save_lyrics, limit_rate,
                            sponsorblock, trim_silence, embed_lyrics, True,
                        )
                    except Exception as exc:
                        idx, status, filename = track_ref["index"], "error", ""
                        emit({
                            "type": "track", "index": idx, "status": "error",
                            "file": "", "error": str(exc), "match": matches_ref[0],
                        })
                    counts[status] += 1
                    if idx is not None and status in ("done", "skipped") and filename:
                        files_by_index[idx] = filename
                        uri = (tracks_by_index.get(idx, {}).get("uri") or "").strip()
                        rel = os.path.basename(filename)
                        if uri and uri_index.get(uri) != rel:
                            uri_index[uri] = rel
                            index_dirty = True
    if index_dirty:
        save_uri_index(out_dir, uri_index)
    if m3u8 and entity_type != "track":
        write_m3u8(out_dir, tracks, files_by_index, playlist_title)
    emit({"type": "done", **counts})


def selftest():
    assert normalize_spotify_url("https://open.spotify.com/playlist/37i9dQZF1DXcBWIGoYBM5M?si=abc")[2] \
        == "https://open.spotify.com/embed/playlist/37i9dQZF1DXcBWIGoYBM5M"
    assert normalize_spotify_url("https://open.spotify.com/intl-de/playlist/37i9dQZF1DXcBWIGoYBM5M")[2] \
        == "https://open.spotify.com/embed/playlist/37i9dQZF1DXcBWIGoYBM5M"
    assert normalize_spotify_url(
        "https://spotify.link/abc123",
        resolver=lambda _: "https://open.spotify.com/track/7aYW9bfmULF9q2hwe2HtpU",
    )[2] == "https://open.spotify.com/embed/track/7aYW9bfmULF9q2hwe2HtpU"
    assert normalize_spotify_url("spotify:track:3zOYmiNOuyDL0ClxJcEJ0T")[0] == "track"
    assert normalize_spotify_url("https://example.com/song") is None
    assert clean_text("Stop The Wedding! (feat. Someone)") == "stop the wedding"
    assert clean_text('Chaleya (From "Jawan")') == "chaleya"
    assert clean_text("Café") == "cafe"
    assert clean_text("காதல்") == "காதல்"
    assert sanitize_filename("A/B: C?") == "A B C"

    track = {"title": "Stop The Wedding!", "artist": "Ashe", "duration_ms": 198840}
    official = {"title": "Stop The Wedding!", "channel": "Ashe - Topic", "duration": 199,
                "description": "Provided to YouTube by Atlantic Records"}
    lyrics = {"title": "Ashe - Stop The Wedding! (Lyrics)", "channel": "WaveMusic", "duration": 200}
    live = {"title": "Ashe: Stop The Wedding! | The Tonight Show", "channel": "Fallon", "duration": 244}
    assert score_candidate(track, official)[0] > score_candidate(track, lyrics)[0]
    assert score_candidate(track, official)[0] > score_candidate(track, live)[0]
    yt_video = {"title": "Ashe - Stop The Wedding! (Official Music Video)", "channel": "Ashe", "duration": 199}
    ytm_song = {"title": "Stop The Wedding!", "channel": "Ashe - Topic", "duration": 199, "from_ytm": True}
    assert score_candidate(track, ytm_song)[0] > score_candidate(track, yt_video)[0]
    close_dur = {"title": "Stop The Wedding!", "channel": "Ashe - Topic", "duration": 199}
    far_dur = {"title": "Stop The Wedding!", "channel": "Ashe - Topic", "duration": 212}
    assert score_candidate(track, close_dur)[0] > score_candidate(track, far_dur)[0]
    film_track = {"title": 'Chaleya (From "Jawan")', "artist": "Anirudh Ravichander, Arijit Singh",
                  "album": "Jawan", "duration_ms": 200000}
    film_audio = {"title": "Chaleya", "channel": "Arijit Singh - Topic", "album": "Jawan", "duration": 200, "from_ytm": True}
    film_video = {"title": "Chaleya Full Video Song | Jawan", "channel": "T-Series", "duration": 225}
    assert score_candidate(film_track, film_audio)[0] > score_candidate(film_track, film_video)[0]
    audio_8d = {"title": "Stop The Wedding! (8D Audio)", "channel": "8D Tunes", "duration": 199}
    audio_3d = {"title": "Stop The Wedding! (3D Audio)", "channel": "3D Tunes", "duration": 199}
    concert = {"title": "Stop The Wedding! Concert Unplugged", "channel": "Fan", "duration": 199}
    assert score_candidate(track, official)[0] > score_candidate(track, audio_8d)[0]
    assert score_candidate(track, official)[0] > score_candidate(track, audio_3d)[0]
    assert score_candidate(track, official)[0] > score_candidate(track, concert)[0]
    alive_track = {"title": "Alive", "artist": "Artist", "duration_ms": 200000}
    alive_cand = {"title": "Alive", "channel": "Artist - Topic", "duration": 200}
    assert score_candidate(alive_track, alive_cand)[0] > 80
    assert ranked_matches(track, [{"title": "Unrelated Podcast", "channel": "Talk", "duration": 4200}]) == []
    assert ranked_matches(track, [{"title": "Completely Different", "channel": "Other", "duration": 199}]) == []
    fuzzy_track = {"title": "Jai Ho", "artist": "A R Rahman", "album": "Slumdog", "duration_ms": 220000}
    fuzzy_good = {"title": "Jai Ho", "artist": "A.R. Rahman", "album": "Slumdog", "duration": 220}
    fuzzy_bad_alb = {"title": "Jai Ho", "artist": "A.R. Rahman", "album": "Live Tour", "duration": 220}
    assert score_candidate(fuzzy_track, fuzzy_good)[0] > score_candidate(fuzzy_track, fuzzy_bad_alb)[0]
    reprise_cand = {"title": "Stop The Wedding! Reprise", "channel": "Ashe - Topic", "duration": 199}
    assert score_candidate(track, official)[0] > score_candidate(track, reprise_cand)[0]
    acoustic_cand = {"title": "Stop The Wedding! Acoustic", "channel": "Ashe - Topic", "duration": 199, "from_ytm": True}
    assert ranked_matches(track, [acoustic_cand])[0]["confidence"] == "low"
    wrong_artist_cand = {"title": "Maahi Mere", "channel": "Release - Topic", "duration": 196, "from_ytm": True}
    assert ranked_matches({"title": "Mere Sohneya", "artist": "Sachet Tandon", "duration_ms": 193000}, [wrong_artist_cand])[0]["confidence"] == "low"
    assert hasattr(w := sys.modules[__name__], "find_second_opinion_candidates")
    assert _duration_limit(40) == 6.0
    assert _duration_limit(200) == 10.0
    assert _duration_limit(600) == 24.0
    assert _token_sort_ratio("artist song", "song artist") == 1.0
    assert _search_title('Pathikichu (From "Vidamuyarchi")') == "Pathikichu"
    assert _search_title("Bohemian Rhapsody - Remastered 2011") == "Bohemian Rhapsody"
    stay_tr = {"title": "Stay", "artist": "Artist", "duration_ms": 180000}
    stay_exact = {"title": "Stay", "channel": "Artist - Topic", "duration": 180}
    stay_extra = {"title": "Stay With Me", "channel": "Artist - Topic", "duration": 180}
    assert score_candidate(stay_tr, stay_exact)[0] > score_candidate(stay_tr, stay_extra)[0]
    assert is_jiosaavn_url("https://www.jiosaavn.com/song/pathikichu/KiwfdyV2e3A")
    assert is_deezer_url("https://www.deezer.com/track/3135556")
    assert is_deezer_url("https://www.deezer.com/en/album/302127")
    dz_data = parse_deezer_data({
        "id": 3135556, "title": "Harder, Better, Faster, Stronger", "duration": 224,
        "isrc": "GBDUW0000059", "artist": {"name": "Daft Punk"},
        "album": {"title": "Discovery", "cover_xl": "https://dz/cover.jpg"},
    }, "track", "https://www.deezer.com/track/3135556")
    assert dz_data["type"] == "track" and dz_data["tracks"][0]["isrc"] == "GBDUW0000059"
    assert dz_data["tracks"][0]["duration_ms"] == 224000
    dz_key = _deezer_track_key("3135556")
    assert len(dz_key) == 16
    dz_cands = parse_deezer_search_results([
        {"id": 3135556, "title": "Harder, Better, Faster, Stronger", "duration": 224,
         "artist": {"name": "Daft Punk"}, "album": {"title": "Discovery"}}
    ])
    dz_ranked = ranked_matches({"title": "Harder, Better, Faster, Stronger", "artist": "Daft Punk", "duration_ms": 224000}, dz_cands)
    assert dz_ranked and dz_ranked[0]["source"] == "Deezer" and dz_ranked[0]["deezer_id"] == "3135556"
    sp_search = _parse_spotify_search_results({
        "tracks": {"items": [{"name": "Song A", "duration_ms": 200000, "artists": [{"name": "Artist A"}],
                              "album": {"name": "Album A", "images": [{"url": "https://img"}]},
                              "external_urls": {"spotify": "https://open.spotify.com/track/123"}}]},
        "albums": {"items": [{"name": "Album A", "total_tracks": 10, "artists": [{"name": "Artist A"}],
                              "images": [{"url": "https://img"}],
                              "external_urls": {"spotify": "https://open.spotify.com/album/456"}}]},
        "playlists": {"items": []},
    })
    assert len(sp_search) == 2 and sp_search[0]["source"] == "Spotify" and sp_search[1]["type"] == "album"
    js_data = parse_jiosaavn_data({
        "songs": [{"id": "8mu91AdM", "title": "Pathikichu", "image": "https://img/150x150.jpg",
                   "more_info": {"album": "Vidaamuyarchi", "duration": "208", "320kbps": "true",
                                 "encrypted_media_url": "ENC==", "singers": "Yogi Sekar"}}]
    }, "song", "https://www.jiosaavn.com/song/pathikichu/KiwfdyV2e3A")
    assert js_data["type"] == "track"
    assert js_data["cover"] == "https://img/500x500.jpg"
    assert js_data["tracks"][0]["jiosaavn_enc"] == "ENC=="
    assert js_data["tracks"][0]["duration_ms"] == 208000
    js_cands = parse_jiosaavn_search_results([
        {"id": "8mu91AdM", "title": "Pathikichu (From &quot;Vidaamuyarchi&quot;)",
         "more_info": {"album": "Vidaamuyarchi", "duration": "209", "320kbps": "true",
                       "encrypted_media_url": "ENC==", "singers": "Yogi Sekar"}}
    ])
    assert js_cands[0]["title"] == 'Pathikichu (From "Vidaamuyarchi")'
    js_ranked = ranked_matches({"title": "Pathikichu", "artist": "Yogi Sekar", "duration_ms": 209000}, js_cands)
    assert js_ranked and js_ranked[0]["confidence"] == "good" and js_ranked[0]["jiosaavn_enc"] == "ENC=="
    assert js_ranked[0]["source"] == "JioSaavn"
    yt_mock = [{"id": "yt1", "title": "Pathikichu", "channel": "Anirudh - Topic", "source": "YouTube Music",
                "duration": 209, "url": "https://music.youtube.com/watch?v=yt1", "score": 92.0, "diff": 0.0, "confidence": "good"}]
    merged = _merge_multi_source_candidates(yt_mock, js_ranked, prefer_jiosaavn=True)
    assert len(merged) == 2 and merged[0]["source"] == "JioSaavn" and merged[1]["source"] == "YouTube Music"
    low_track = {"title": 'En Kadhal Nerupae (From "Ottam")', "artist": "A.R. Rahman, Unnikrishnan", "duration_ms": 376000}
    low_yt = [{"id": "yt_wrong", "title": "Duet - En Kadhale", "channel": "A.R. Rahman", "source": "YouTube",
               "duration": 361, "url": "https://www.youtube.com/watch?v=yt_wrong", "score": -8.7, "diff": 15.0, "confidence": "low"}]
    low_js = [{"id": "js_right", "title": "En Kadhal Neruppe", "channel": "Unnikrishnan, K. S. Chithra", "source": "JioSaavn",
               "duration": 415, "url": "jiosaavn://js_right", "jiosaavn_enc": "ENC", "score": -57.5, "diff": 39.0, "confidence": "low"}]
    low_merged = _merge_multi_source_candidates(low_yt, low_js, prefer_jiosaavn=True, track=low_track)
    assert low_merged[0]["id"] == "js_right"
    ext_cand = {"title": "Stop The Wedding! Extended Mix", "channel": "Ashe - Topic", "duration": 199, "from_ytm": True}
    assert ranked_matches(track, [ext_cand])[0]["confidence"] == "low"
    leo_track = {"title": "Naa Ready", "artist": "Anirudh Ravichander", "album": "Leo (Tamil)", "duration_ms": 248000}
    leo_ta = {"title": "Naa Ready (From \"Leo\")", "channel": "Anirudh - Topic", "album": "Leo (Tamil)", "duration": 248, "from_ytm": True}
    leo_hi = {"title": "Naa Ready (Hindi)", "channel": "Anirudh - Topic", "album": "Leo (Hindi)", "duration": 248, "from_ytm": True}
    assert score_candidate(leo_track, leo_ta)[0] > score_candidate(leo_track, leo_hi)[0]
    assert ranked_matches(leo_track, [leo_hi])[0]["confidence"] == "low"
    assert not _language_mismatch({"title": "Naa Ready", "album": "Leo"}, {"title": "Naa Ready (Tamil)"})[0]
    desc_cand = {"title": "Pathikichu", "channel": "Anirudh Ravichander", "duration": 209,
                 "description": "Provided to YouTube by Sony Music\nYogi Sekar · Amogh Balaji", "from_ytm": True}
    assert ranked_matches({"title": "Pathikichu", "artist": "Yogi Sekar", "duration_ms": 209000}, [desc_cand])[0]["confidence"] == "good"
    sc_ranked = ranked_matches(track, [{"title": "Stop The Wedding!", "uploader": "Ashe", "duration": 199,
                                        "webpage_url": "https://soundcloud.com/ashe/stop-the-wedding"}])
    assert sc_ranked and sc_ranked[0]["url"] == "https://soundcloud.com/ashe/stop-the-wedding"
    assert _lyrics_match_ok({"title": "Chaleya", "artist": "Arijit Singh"}, {"trackName": "Chaleya", "artistName": "Arijit Singh"})
    assert not _lyrics_match_ok({"title": "Chaleya", "artist": "Arijit Singh"}, {"trackName": "Other Song", "artistName": "Someone Else"})
    assert track_output_path({"index": 2, "disc": 3, "artist": "Art", "title": "Song"}, "/tmp", "m4a", "{disc}-{index} - {title}")[0] == "03-02 - Song"
    assert track_output_path({"index": 1, "artist": "Art", "title": "Song"}, "/tmp", "m4a", "{index} - {artist} - {title}")[0] == "01 - Art - Song"
    assert track_output_path({"index": 1, "artist": "Art", "title": "Song"}, "/tmp", "m4a", "{artist} - {title}")[0] == "Art - Song"
    assert _parse_podcast_duration("1:02:03") == 3723000
    assert _parse_podcast_duration("02:03") == 123000
    assert _parse_podcast_duration("45") == 45000
    rss_xml = """<rss xmlns:itunes="http://www.itunes.com/dtds/podcast-1.0.dtd"><channel>
        <title>Wild South Raiders Podcast</title><itunes:author>WSR</itunes:author>
        <item><title>S01E23: Dorothy</title><pubDate>Sat, 05 Dec 2026 10:00:00 +0000</pubDate>
        <itunes:duration>01:15:00</itunes:duration>
        <enclosure url="https://cdn.example/ep23.mp3" type="audio/mpeg" length="12345"/></item>
    </channel></rss>"""
    parsed_rss = parse_rss_feed(rss_xml, "https://example.com/rss")
    assert parsed_rss["title"] == "Wild South Raiders Podcast" and len(parsed_rss["entries"]) == 1
    assert verify_podcast_feed(parsed_rss, "Wild South Raiders Podcast", [])
    assert not verify_podcast_feed(parsed_rss, "Completely Different Show", [{"title": "Unrelated"}])
    ep_matches = match_podcast_episodes([{"title": "S01E23 Dorothy", "date": "2026-12-05", "duration_ms": 4500000}], parsed_rss["entries"])
    assert len(ep_matches) == 1 and ep_matches[0]["directUrl"] == "https://cdn.example/ep23.mp3"
    assert track_output_path({"index": 1, "artist": "Art", "title": "Song"}, "/tmp", "m4a", "{title}")[0] == "Song"
    assert track_output_path(
        {"index": 1, "artist": "Art", "album": "Alb", "date": "2024-05-01", "title": "Song"},
        "/tmp", "m4a", "{artist}/{album} ({year})/{index} - {title}",
    )[1] == os.path.join("/tmp", "Art", "Alb (2024)", "01 - Song.m4a")
    assert ".." not in track_output_path({"index": 1, "artist": "Art", "title": "Song"}, "/tmp", "m4a", "../{title}")[1]
    os.environ["TRACKDROP_COOKIES"] = "firefox"
    assert _ytdlp_extra_args() == ["--cookies-from-browser", "firefox"]
    os.environ["TRACKDROP_COOKIES"] = "/tmp/cookies.txt"
    assert _ytdlp_extra_args() == ["--cookies", "/tmp/cookies.txt"]
    os.environ["TRACKDROP_PROXY"] = "socks5://127.0.0.1:1080"
    assert _ytdlp_extra_args() == ["--cookies", "/tmp/cookies.txt", "--proxy", "socks5://127.0.0.1:1080"]
    os.environ.pop("TRACKDROP_COOKIES", None)
    os.environ.pop("TRACKDROP_PROXY", None)
    assert ranked_matches(track, [live, lyrics, official])[0]["confidence"] == "good"
    assert ranked_matches(track, [live])[0]["confidence"] == "low"
    assert ranked_matches({"title": "Stop The Wedding!", "artist": "Ashe"}, [official])[0]["confidence"] == "good"
    yt_data = parse_youtube_json({
        "title": "YT Mix",
        "uploader": "Channel",
        "entries": [{"id": "abc123", "title": "Song One", "artist": "Artist One", "duration": 185}],
    }, "https://music.youtube.com/playlist?list=PL123")
    assert yt_data["type"] == "playlist"
    assert yt_data["tracks"][0]["directUrl"] == "https://www.youtube.com/watch?v=abc123"
    assert yt_data["tracks"][0]["duration_ms"] == 185000
    assert is_direct_ytdlp_url("https://soundcloud.com/artist/sets/my-set")
    assert is_direct_ytdlp_url("https://artist.bandcamp.com/album/my-album")
    bc_data = parse_youtube_json({
        "title": "My Album",
        "uploader": "Artist",
        "entries": [{"url": "https://artist.bandcamp.com/track/one", "title": "One", "duration": 120}],
    }, "https://artist.bandcamp.com/album/my-album")
    assert bc_data["type"] == "album"
    assert bc_data["tracks"][0]["directUrl"] == "https://artist.bandcamp.com/track/one"
    am_html = (
        '<script type="application/ld+json">{"name":"My Album","byArtist":{"name":"Artist AM"}}</script>'
        '<script id="serialized-server-data">[{"id":"111","type":"songs","attributes":'
        '{"name":"AM Song","artistName":"Artist AM","albumName":"My Album","durationInMillis":210000,'
        '"previews":[{"url":"https://audio.example/p.m4a"}]}}]</script>'
    )
    am_data = parse_apple_music_html(am_html, "https://music.apple.com/us/album/my-album/123")
    assert am_data["type"] == "album"
    assert am_data["tracks"][0]["title"] == "AM Song"
    assert am_data["tracks"][0]["duration_ms"] == 210000
    assert am_data["tracks"][0]["uri"] == "apple:track:111"
    assert _phonetic_romanize("Ratchasan") == _phonetic_romanize("Ratsasan")
    assert _phonetic_romanize("Elangathu Veesudhe") == _phonetic_romanize("Elangathu Veesudhey")
    assert _phonetic_romanize("Minnalea") == _phonetic_romanize("Minnalae")
    assert _any_artist_matches(["s p balasubrahmanyam"], {"channel": "SPB - Topic"})
    assert ranked_matches(
        {"title": "Naan Romba", "artist": "Ranjith Govind", "duration_ms": 245000},
        [{"title": "Naan Romba", "channel": "Vidhya Sagar, Ranjith", "duration": 246, "jiosaavn_enc": "x"}],
    )[0]["confidence"] == "good"
    assert ranked_matches(
        {"title": "Yean Penendru", "artist": "Mohammed Aslam", "duration_ms": 320000},
        [{"title": "Yean Penendru Mohd Aslam", "channel": "Siva C., Srinivasan", "duration": 321, "jiosaavn_enc": "x"}],
    )[0]["confidence"] == "good"
    assert "Ratsasan" in _expand_romanization_queries("Ratchasan")
    assert ranked_matches(
        {"title": "Unna Vida", "artist": "Kamal Haasan, Shreya Ghoshal", "duration_ms": 385000},
        [{"title": "Unna Vida", "channel": "Kamal Hassan, Shreya Goshal", "duration": 385, "jiosaavn_enc": "x"}],
    )[0]["confidence"] == "good"
    assert ranked_matches(
        {"title": "Endhan Nenjil", "artist": "S.Janaki K.J. Yesudas", "duration_ms": 289000},
        [{"title": "Endhan Nenjil", "channel": "K.J. Yesudas, S. Janaki", "duration": 289, "jiosaavn_enc": "x"}],
    )[0]["confidence"] == "good"
    assert ranked_matches(
        {"title": "Isaiyil Thodanguthamma", "artist": "Ajai Chakravarthi", "duration_ms": 344000},
        [{"title": "Isaiyil Thodanguthamma", "channel": "Ajay Chakraborty", "duration": 345, "jiosaavn_enc": "x"}],
    )[0]["confidence"] == "good"
    print("selftest ok")


def main():
    def _handle_sigterm(signum, frame):
        raise SystemExit(128 + signum)
    signal.signal(signal.SIGTERM, _handle_sigterm)
    parser = argparse.ArgumentParser(description="TrackDrop worker")
    sub = parser.add_subparsers(dest="command", required=True)

    fetch = sub.add_parser("fetch")
    fetch.add_argument("url")
    fetch.add_argument("--html", help="Read embed HTML from a file (offline tests)")

    srch = sub.add_parser("search")
    srch.add_argument("query")

    download = sub.add_parser("download")
    download.add_argument("--tracks", required=True)
    download.add_argument("--out", required=True)
    download.add_argument("--format", default="original", choices=("original", "m4a", "mp3", "opus"))
    download.add_argument("--quality", default="0", type=lambda s: s if s == "0" else s.upper(),
                          choices=("0", "320K", "192K", "128K"))
    download.add_argument("--template", default=DEFAULT_TEMPLATE)
    download.add_argument("--limit", type=int, default=0)
    download.add_argument("--limit-rate", default="")
    download.add_argument("--jobs", type=int, default=4)
    download.add_argument("--match-jobs", type=int, default=None)
    download.add_argument("--no-art", action="store_true")
    download.add_argument("--no-spotify-cover", action="store_true")
    download.add_argument("--force", action="store_true")
    download.add_argument("--m3u8", action="store_true")
    download.add_argument("--lyrics", action="store_true")
    download.add_argument("--embed-lyrics", action="store_true")
    download.add_argument("--sponsorblock", action="store_true")
    download.add_argument("--save-cover", action="store_true")
    download.add_argument("--trim-silence", action="store_true")
    download.add_argument("--normalize", action="store_true")
    download.add_argument("--cookies", default="")
    download.add_argument("--proxy", default="")
    download.add_argument("--match-only", action="store_true")
    download.add_argument("--prefer-jiosaavn", dest="prefer_jiosaavn", action="store_true", default=True)
    download.add_argument("--no-prefer-jiosaavn", dest="prefer_jiosaavn", action="store_false")
    download.add_argument("--deezer-arl", default="")
    download.add_argument("--cover-size", type=int, default=0, choices=(0, 640, 300))
    download.add_argument("--musicbrainz", action="store_true")

    cands = sub.add_parser("candidates")
    cands.add_argument("--title", required=True)
    cands.add_argument("--artist", default="")
    cands.add_argument("--duration-ms", type=int, default=0)
    cands.add_argument("--prefer-jiosaavn", dest="prefer_jiosaavn", action="store_true", default=True)
    cands.add_argument("--no-prefer-jiosaavn", dest="prefer_jiosaavn", action="store_false")

    sub.add_parser("selftest")

    args = parser.parse_args()
    try:
        if args.command == "fetch":
            emit(fetch_playlist(args.url, args.html))
        elif args.command == "search":
            emit(search_music(args.query))
        elif args.command == "candidates":
            tr_obj = {"title": args.title, "artist": args.artist, "duration_ms": args.duration_ms}
            emit({"candidates": find_multi_source_candidates(tr_obj, prefer_jiosaavn=args.prefer_jiosaavn)})
        elif args.command == "download":
            if getattr(args, "cookies", ""):
                os.environ["TRACKDROP_COOKIES"] = args.cookies
            if getattr(args, "proxy", ""):
                os.environ["TRACKDROP_PROXY"] = args.proxy
            if getattr(args, "deezer_arl", ""):
                os.environ["TRACKDROP_DEEZER_ARL"] = args.deezer_arl
            if getattr(args, "normalize", False):
                os.environ["TRACKDROP_NORMALIZE"] = "1"
            download_all(args.tracks, args.out, args.format, args.limit,
                         embed_art=not args.no_art, force=args.force, jobs=args.jobs,
                         match_jobs=args.match_jobs, use_spotify_cover=not args.no_spotify_cover,
                         quality=args.quality, template=args.template, m3u8=args.m3u8,
                         save_lyrics=args.lyrics, limit_rate=args.limit_rate,
                         sponsorblock=args.sponsorblock, save_cover=args.save_cover,
                         trim_silence=args.trim_silence, embed_lyrics=args.embed_lyrics,
                         match_only=args.match_only, prefer_jiosaavn=args.prefer_jiosaavn,
                         cover_size=args.cover_size, enrich_metadata=args.musicbrainz)
        elif args.command == "selftest":
            selftest()
    except Exception as exc:
        emit({"type": "error", "error": str(exc)})
        sys.exit(1)


if __name__ == "__main__":
    main()
