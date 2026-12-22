import json
import sys
import time

cmd = sys.argv[1]
if cmd == "fetch":
    print(json.dumps({
        "title": "Fake Playlist",
        "subtitle": "TrackDrop",
        "cover": "",
        "tracks": [
            {"index": 1, "title": "First Song", "artist": "One", "duration_ms": 180000},
            {"index": 2, "title": "Second Song", "artist": "Two", "duration_ms": 200000},
        ],
    }), flush=True)
elif cmd == "download":
    if "--slow" in sys.argv:
        time.sleep(30)
        sys.exit(0)
    with open(sys.argv[sys.argv.index("--out") + 1] + "/args.txt", "w") as f:
        f.write(" ".join(sys.argv))
    for i in (1, 2):
        print(json.dumps({"type": "track", "index": i, "status": "searching"}), flush=True)
        print(json.dumps({"type": "track", "index": i, "status": "matched",
                          "match": {"title": "First Song" if i == 1 else "Second Song",
                                    "channel": "One - Topic", "confidence": "good"}}), flush=True)
        print(json.dumps({"type": "track", "index": i, "status": "downloading"}), flush=True)
        print(json.dumps({"type": "progress", "index": i, "percent": 50}), flush=True)
        print(json.dumps({"type": "track", "index": i, "status": "done",
                          "file": "/tmp/song.m4a"}), flush=True)
    print(json.dumps({"type": "done", "done": 2, "skipped": 0, "error": 0}), flush=True)
