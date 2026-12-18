"""Run a small CPU inference test without opening a camera or writing a live feed."""
import hashlib
import sys
from pathlib import Path

app = Path(__file__).resolve().parent / "app"
sys.path.insert(0, str(app))
for entry in (app / "data/SHA256SUMS").read_text().splitlines():
    digest, filename = entry.split()
    if hashlib.sha256((app / "data" / filename).read_bytes()).hexdigest() != digest:
        sys.exit(f"校验失败 {filename}")

import model

print("后端", model.initialize(cpu=True))
for name in ("square", "hall"):
    cap = model.cv.VideoCapture(str(app / "data" / f"{name}.mp4"))
    tracker = model.Tracker()
    fps = cap.get(model.cv.CAP_PROP_FPS)
    previous = set()
    try:
        for i in range(3):
            ok, frame = cap.read()
            if not ok or fps <= 0:
                sys.exit(f"{name} 读取失败")
            h, w = frame.shape[:2]
            tracks, _ = tracker.update(model.detect(frame), i / fps, w, h, .14 if name == "square" else .22)
            ids = {r[0] for r in tracks}
            visible = sum(0 <= r[5] <= 1 and 0 <= r[6] <= 1 for r in tracks)
            if not visible or (i and not ids.intersection(previous)):
                sys.exit(f"{name} 缺少有效落点或连续轨迹")
            print(name, "帧", i + 1, "检出", len(ids), "有效落点", visible)
            previous = ids
    finally:
        cap.release()
