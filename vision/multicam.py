"""Local files, or an approved stream URL supplied via env:NAME. No frame storage."""
import argparse
import json
import os
import sys
import time
from datetime import datetime, timezone
from pathlib import Path
import cv2 as cv
import numpy as np

ROOT = Path(__file__).resolve().parent


def project(H, xy):
    p = H @ np.array([*xy, 1.0])
    if abs(p[2]) < 1e-8:
        raise ValueError("落点不可投影")
    return p[:2] / p[2]


def calibrate(cameras):
    seen = set()
    for c in cameras:
        for key in ("id", "name", "source"):
            item = (key, c[key])
            if item in seen:
                raise ValueError("重复机位、输入或区域，禁止叠加")
            seen.add(item)
        img, world = [np.asarray(c[k], np.float32) for k in ("image", "ground")]
        if (len(img) < 4 or img.shape != world.shape or not cv.isContourConvex(img)
                or not cv.isContourConvex(world) or np.any((img < 0) | (img > 1))
                or len(c["check"]) < 2 or c["capacity"] <= 0 or c["radius"] <= 0):
            raise ValueError("标定参数无效")
        H, _ = cv.findHomography(img, world, 0)
        if H is None or np.linalg.cond(H) > 1e8:
            raise ValueError("退化的控制点")
        errors = []
        for u, v, x, y in c["check"]:
            if cv.pointPolygonTest(img, (u, v), False) < 0 or np.min(np.linalg.norm(img-[u,v],axis=1)) < 1e-5:
                raise ValueError("检查点须在区域内且独立于控制点")
            errors.append(np.linalg.norm(project(H, (u,v)) - [x,y]))
        if not np.isfinite(errors).all() or max(errors) > 1:
            raise ValueError("检查点最大误差超过 1 米")
        yield img, H, float(max(errors))


def measure(c, calibration, rows, captured):
    polygon, H, error = calibration
    feet = []
    for row in rows:
        uv = tuple(row[5:7])  # Tracker inset=0 gives normalized bottom centers
        if cv.pointPolygonTest(polygon, uv, False) >= 0:
            feet.append(project(H, uv).round(2).tolist())
    return dict(name=c["name"], camera=c["id"], capacity=c["capacity"], radius=c["radius"],
                captured=captured, count=len(feet), localXY=feet, checkMaxM=error)


def snapshot(points, now):
    fresh = [p for p in points if 0 <= now - p["captured"] < 4]
    return dict(updated=datetime.fromtimestamp(now, timezone.utc).isoformat(),
                source="pilot-test", points=fresh,
                expiresAt=min((p["captured"]+4 for p in fresh), default=now))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--config", type=Path, default=ROOT/"cameras.json")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--frames", type=int, default=3, help="0 runs until end of input")
    args = parser.parse_args()
    output = args.out.resolve()
    config = args.config.resolve()
    cameras = json.loads(config.read_text())
    transforms = list(calibrate(cameras))
    sys.path.insert(0, str(ROOT/"app"))
    import model
    print(model.initialize(cpu=True))
    streams = []
    try:
        for c in cameras:
            src = c["source"]
            if src.startswith("env:"):
                cap = cv.VideoCapture(os.environ[src[4:]], cv.CAP_FFMPEG,
                                      [cv.CAP_PROP_OPEN_TIMEOUT_MSEC, 3000, cv.CAP_PROP_READ_TIMEOUT_MSEC, 1500])
            else:
                cap = cv.VideoCapture(str(config.parent/src))
            streams.append((cap, model.Tracker()))
        i = 0
        while not args.frames or i < args.frames:
            results = []
            for c, transform, (cap, tracker) in zip(cameras, transforms, streams):
                ok, frame = cap.read()
                if not ok:
                    continue
                captured = time.time()
                h, w = frame.shape[:2]
                rows, _ = tracker.update(model.detect(frame), i/max(1, cap.get(cv.CAP_PROP_FPS)), w, h, 0)
                results.append(measure(c, transform, rows, captured))
            data = snapshot(results, time.time())
            tmp = output.with_name(output.name + ".tmp")
            tmp.write_text(json.dumps(data, ensure_ascii=False, allow_nan=False))
            tmp.replace(output)
            print(i+1, [(p["name"],p["count"]) for p in data["points"]], flush=True)
            if not results:
                sys.exit("无可用帧，已清空点位")
            i += 1
    finally:
        for cap, _ in streams:
            cap.release()


if __name__ == "__main__":
    main()
