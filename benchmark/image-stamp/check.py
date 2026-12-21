import json
from pathlib import Path

import numpy as np
from PIL import Image

root = Path(__file__).resolve().parents[2] / "build/image-stamp"
for device in ["gpu", "sw"]:
    for scale in [1, 2, 2.5, 4]:
        assert (root / f"{device}-{scale}/pair.json").is_file()
c = np.array(Image.open(root / "chart.png")).astype(float)
c[:, :, :3] *= c[:, :, 3:] / 255
for folder in sorted(root.glob("*-*")):
    for p in sorted(folder.glob("*.json")):
        rec = json.loads(p.read_text())
        print(folder.name, p.stem, round(rec.get("median", 0), 2), end=" ")
        errors = []
        boxes = []
        for i, s in enumerate(rec["shots"]):
            a = np.fromfile(p.with_name(p.stem + f"-{i}.bin"), np.uint8).reshape(
                240, 360, 4
            )
            y, x = np.where(a[:, :, 3] > 0)
            w, h = s["w"], s["h"]
            yy, xx = np.indices((240, 360))
            u = np.floor(
                ((xx + 0.5 - 180 - (w % 2 == 1) * 0.5) / w + 0.5) * 64 + 1e-7
            ).astype(int)
            v = np.floor(
                ((yy + 0.5 - 120 - (h % 2 == 1) * 0.5) / h + 0.5) * 64 + 1e-7
            ).astype(int)
            valid = (u >= 0) & (u < 64) & (v >= 0) & (v < 64)
            b = np.zeros_like(a, dtype=float)
            b[valid] = c[v[valid], u[valid]]
            diff = np.abs(b - a)
            errors.append(int((diff.max(axis=2) > 1.5).sum()) + s["strays"])
            boxes.append((int(np.ptp(x)) + 1, int(np.ptp(y)) + 1) if len(x) else None)
            if i == 0:
                print(
                    "first",
                    boxes[0],
                    round(float(diff.sum() / (4 * w * h)), 3),
                    end=" ",
                )
        print(errors)
        if p.stem in ["fish", "far", "mosaic"]:
            print(boxes)
        if p.stem == "pair":
            assert len(errors) == 16 and not any(errors)
            assert all(s["count"] == s["h"] for s in rec["shots"])
            assert not rec["widths"]
        if p.stem == "preset":
            assert errors[0] == 0
        if rec["widths"]:
            print("Failed widths:", len(rec["widths"]))
