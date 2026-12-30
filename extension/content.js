(() => {
  const PORTS = [38472, 38473, 38474, 38475, 38476];

  async function findTrackDropUrl() {
    for (const port of PORTS) {
      try {
        const res = await fetch(`http://127.0.0.1:${port}/ping`, { signal: AbortSignal.timeout(800) });
        if (res.ok) {
          const info = await res.json();
          if (info && info.app === "trackdrop")
            return `http://127.0.0.1:${port}`;
        }
      } catch (_) {}
    }
    return null;
  }

  function expectedTrackTotal() {
    const header = document.querySelector('[data-testid="playlist-page"], main');
    if (!header) return 0;
    const text = header.innerText || "";
    const m = text.match(/(\d[\d,]*)\s+(?:songs|tracks|numre|titler)\b/i);
    return m ? parseInt(m[1].replace(/,/g, ""), 10) : 0;
  }

  function detectType() {
    const p = location.pathname;
    if (p.includes("/album/")) return "album";
    if (p.includes("/artist/")) return "artist";
    return "playlist";
  }

  function findScrollContainer(firstRow) {
    let sc = firstRow.parentElement;
    while (
      sc &&
      sc !== document.body &&
      !(sc.scrollHeight > sc.clientHeight + 40 && /(auto|scroll)/.test(getComputedStyle(sc).overflowY))
    ) {
      sc = sc.parentElement;
    }
    return sc || document.scrollingElement;
  }

  async function extractAndSend(onProgress) {
    const root = document.querySelector('[data-testid="playlist-tracklist"]') || document;
    const initialRows = [...root.querySelectorAll('[data-testid="tracklist-row"]')].filter(
      (r) => !r.closest('[data-testid="recommended-track-list"]')
    );
    if (!initialRows.length) {
      throw new Error("No tracks found on this Spotify page.");
    }

    const baseUrl = await findTrackDropUrl();
    if (!baseUrl) {
      throw new Error("TrackDrop is not running. Open TrackDrop first and try again.");
    }

    const sc = findScrollContainer(initialRows[0]);
    const expected = expectedTrackTotal();
    const seen = new Map();

    const grab = () => {
      for (const r of root.querySelectorAll('[data-testid="tracklist-row"]')) {
        if (r.closest('[data-testid="recommended-track-list"]')) continue;
        const link = r.querySelector('a[href*="/track/"]');
        const titleEl = r.querySelector('a[href*="/track/"] div') || link;
        const title = titleEl ? titleEl.textContent.trim() : "";
        if (!title) continue;

        const artists = [...r.querySelectorAll('a[href*="/artist/"]')]
          .map((a) => a.textContent.trim())
          .filter(Boolean)
          .join(", ");
        const durText = (r.querySelector('[data-testid="duration"], [aria-colindex="5"]')?.textContent || "").trim();
        const parts = durText.split(":").map(Number);
        const ms =
          parts.length === 2
            ? (parts[0] * 60 + parts[1]) * 1000
            : parts.length === 3
            ? (parts[0] * 3600 + parts[1] * 60 + parts[2]) * 1000
            : 0;

        const rowWrap = r.closest("[aria-rowindex]");
        const rowIdx = rowWrap ? rowWrap.getAttribute("aria-rowindex") : "";
        const href = link ? link.getAttribute("href") : "";
        const key = rowIdx ? `row:${rowIdx}` : href || `${title}|${artists}`;
        if (!seen.has(key)) {
          seen.set(key, {
            title,
            artist: artists,
            duration_ms: ms,
            uri: href && href.includes("/track/") ? `spotify:track:${href.split("/track/")[1].split("?")[0]}` : "",
          });
        }
      }
    };

    const prevTop = sc.scrollTop;
    sc.scrollTop = 0;
    await new Promise((r) => setTimeout(r, 350));

    const step = Math.max(320, Math.floor((sc.clientHeight || 600) * 0.65));
    let idle = 0;
    let prevCount = 0;
    let bottomIdle = 0;

    while (idle < 20) {
      grab();
      if (onProgress) onProgress(seen.size, expected);
      if (expected > 0 && seen.size >= expected) break;

      const atBottom = sc.scrollTop + sc.clientHeight >= sc.scrollHeight - 12;
      if (seen.size === prevCount) {
        idle += 1;
        if (atBottom) bottomIdle += 1;
      } else {
        prevCount = seen.size;
        idle = 0;
        bottomIdle = 0;
      }

      if (atBottom && bottomIdle >= 10) break;
      sc.scrollTop += step;
      await new Promise((r) => setTimeout(r, 450));
    }

    grab();
    sc.scrollTop = prevTop;

    const title = (document.querySelector("h1")?.textContent || document.title || "Spotify Playlist").trim();
    const cover = document.querySelector('meta[property="og:image"]')?.getAttribute("content") || "";
    const payload = {
      title,
      subtitle: "Imported from Spotify browser",
      cover,
      type: detectType(),
      url: location.href,
      tracks: [...seen.values()],
    };

    const resp = await fetch(`${baseUrl}/import`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(payload),
    });
    const data = await resp.json().catch(() => ({}));
    if (!resp.ok) {
      throw new Error(data.error || `TrackDrop returned HTTP ${resp.status}`);
    }
    return data.count || payload.tracks.length;
  }

  chrome.runtime.onMessage.addListener((msg, _sender, sendResponse) => {
    if (msg && msg.type === "EXTRACT_SPOTIFY") {
      extractAndSend()
        .then((count) => sendResponse({ ok: true, count }))
        .catch((err) => sendResponse({ ok: false, error: err.message || String(err) }));
      return true;
    }
  });

  function ensureFloatingButton() {
    const isList = /\/(playlist|album|artist|collection\/tracks)\b/.test(location.pathname);
    let btn = document.getElementById("trackdrop-send-btn");
    if (!isList) {
      if (btn) btn.remove();
      return;
    }
    if (btn) return;
    btn = document.createElement("button");
    btn.id = "trackdrop-send-btn";
    btn.textContent = "Send to TrackDrop";
    btn.style.cssText =
      "position:fixed;bottom:24px;right:24px;z-index:999999;background:#1db954;color:#0b1116;" +
      "border:none;border-radius:999px;padding:10px 18px;font:700 13px system-ui,sans-serif;" +
      "cursor:pointer;box-shadow:0 6px 20px rgba(0,0,0,.45);transition:transform .12s ease;";
    btn.onmouseenter = () => { btn.style.transform = "scale(1.04)"; };
    btn.onmouseleave = () => { btn.style.transform = "scale(1)"; };
    btn.onclick = async () => {
      if (btn.disabled) return;
      btn.disabled = true;
      const orig = "Send to TrackDrop";
      try {
        const count = await extractAndSend((n, exp) => {
          btn.textContent = exp ? `TrackDrop: ${n}/${exp}…` : `TrackDrop: ${n}…`;
        });
        btn.textContent = `Sent ${count} tracks ✓`;
        setTimeout(() => { btn.textContent = orig; btn.disabled = false; }, 2500);
      } catch (err) {
        btn.textContent = err.message || "Error";
        setTimeout(() => { btn.textContent = orig; btn.disabled = false; }, 3500);
      }
    };
    document.body.appendChild(btn);
  }

  let lastHref = location.href;
  setInterval(() => {
    if (location.href !== lastHref) lastHref = location.href;
    ensureFloatingButton();
  }, 1500);
  ensureFloatingButton();
})();
