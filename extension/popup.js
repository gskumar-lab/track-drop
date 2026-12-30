const PORTS = [38472, 38473, 38474, 38475, 38476];
const statusEl = document.getElementById("status");
const sendBtn = document.getElementById("sendBtn");

async function checkConnection() {
  for (const port of PORTS) {
    try {
      const res = await fetch(`http://127.0.0.1:${port}/ping`, { signal: AbortSignal.timeout(700) });
      if (res.ok) {
        const data = await res.json();
        if (data && data.app === "trackdrop") {
          return data.version || "";
        }
      }
    } catch (_) {}
  }
  return null;
}

(async () => {
  const ver = await checkConnection();
  const [tab] = await chrome.tabs.query({ active: true, currentWindow: true });
  const isSpotify = tab && tab.url && tab.url.startsWith("https://open.spotify.com/");

  if (!ver) {
    statusEl.textContent = "TrackDrop is not running. Open TrackDrop first.";
    statusEl.className = "status err";
    return;
  }
  if (!isSpotify) {
    statusEl.textContent = `Connected to TrackDrop v${ver}. Open a Spotify playlist, album, or Liked Songs tab.`;
    statusEl.className = "status";
    return;
  }

  statusEl.textContent = `Connected to TrackDrop v${ver}`;
  statusEl.className = "status ok";
  sendBtn.disabled = false;

  sendBtn.onclick = async () => {
    sendBtn.disabled = true;
    statusEl.textContent = "Collecting tracks from Spotify…";
    statusEl.className = "status";
    try {
      const resp = await chrome.tabs.sendMessage(tab.id, { type: "EXTRACT_SPOTIFY" });
      if (resp && resp.ok) {
        statusEl.textContent = `Sent ${resp.count} tracks to TrackDrop ✓`;
        statusEl.className = "status ok";
      } else {
        statusEl.textContent = (resp && resp.error) || "Could not extract tracks.";
        statusEl.className = "status err";
      }
    } catch (err) {
      statusEl.textContent = "Reload the Spotify tab once and try again.";
      statusEl.className = "status err";
    } finally {
      sendBtn.disabled = false;
    }
  };
})();
