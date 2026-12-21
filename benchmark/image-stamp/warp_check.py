"""Compare continuous grid displacement and actual premultiplied RGBA readbacks."""

import csv
import json

import numpy as np
from warp import CASES, MODES, OUT, PROBE, D, chart


def conflicts(device):
    folder = OUT / (device + "-2")
    alpha = np.asarray(chart())[:, :, 3]
    reads = []
    for i, (w, h) in enumerate([(160, 64), (160, 96)]):
        pixels = np.fromfile(folder / f"{PROBE}-{i}.bin", np.uint8).reshape(240, 360, 4)
        region = pixels[120 - h // 2 : 120 + h // 2, 180 - w // 2 : 180 + w // 2]
        assert (region[:, :, 3] == 255).all()
        addresses = {}
        for y, x in np.ndindex(h, w):
            # Exclude exact ties in the reference nearest-neighbour rule.
            if ((2 * x + 1) * 32) % w == 0 or ((2 * y + 1) * 32) % h == 0:
                continue
            u, v = (2 * x + 1) * 32 // w, (2 * y + 1) * 32 // h
            r, g, b, _ = map(int, region[y, x])
            key = (r + 256 * (b % 16), g + 256 * (b // 16))
            assert key not in addresses
            addresses[key] = (x, y, u, v, int(alpha[v, u]))
        reads.append(addresses)
    left, right = reads
    common = left.keys() & right.keys()
    bad = [
        (key, left[key], right[key])
        for key in sorted(common)
        if left[key][-1] != right[key][-1]
    ]
    print(device, "common", len(common), "conflicting alpha", len(bad))
    if bad:
        print(max(bad, key=lambda item: abs(item[1][-1] - item[2][-1])))
    return bad


def displacement(w, h, a, b, f0):
    # Predict where the same points on the calibrated image land at a new ratio.
    v, u = np.mgrid[-0.5:0.5:101j, -0.5:0.5:101j]
    f = (w / h) * (b / a)
    scale = np.hypot(u * a / D, 1 + v * b / (D * f0)) ** (f0 / f - 1)
    dx = w * u * (scale - 1)
    dy = h * (f * D / b * ((1 + v * b / (D * f0)) * scale - 1) - v)
    dist = np.hypot(dx, dy)
    return dist.max(), np.sqrt(np.mean(dist**2))


def analyze():
    im = np.asarray(chart(), float)
    im[:, :, :3] *= im[:, :, 3:] / 255
    y, x = np.indices((240, 360))
    for device in ("gpu", "sw"):
        folder = OUT / (device + "-2")
        for name, params in MODES.items():
            meta = json.loads((folder / (name + ".json")).read_text())
            for i, ((w, h), record) in enumerate(
                zip(CASES, meta["shots"], strict=True)
            ):
                assert (record["w"], record["h"]) == (w, h)
                assert record["count"] == 1 and not record["strays"]
                image = np.fromfile(folder / f"{name}-{i}.bin", np.uint8).reshape(
                    240, 360, 4
                )
                u = (x - 180 + w // 2 + 0.5) * 64 / w
                v = (y - 120 + h // 2 + 0.5) * 64 / h
                valid = (u >= 0) & (u < 64) & (v >= 0) & (v < 64)
                ref = np.zeros_like(image, dtype=float)
                ref[valid] = im[v[valid].astype(int), u[valid].astype(int)]
                d = np.abs(image - ref)
                max_dev, rms = displacement(w, h, *params)
                if abs(w / h - params[0] / params[1] * params[2]) < 1e-10:
                    assert max_dev < 1e-9
                border = np.count_nonzero(image[:, :, 3][~valid])
                mask = d.max(2) > 1.5
                yield {
                    "device": device,
                    "method": name,
                    "w": w,
                    "h": h,
                    "max_px": round(max_dev, 4),
                    "rms_px": round(rms, 4),
                    "bad_pct": round(100 * mask.sum() / (w * h), 3),
                    "mae": round(d.sum() / (w * h * 4), 3),
                    "outside": border,
                    "alpha_mae": round(d[:, :, 3].sum() / (w * h), 3),
                }


if __name__ == "__main__":
    for w, h in CASES:
        np.testing.assert_allclose(
            displacement(w, h, *MODES["bend128"]),
            displacement(w, h, *MODES["aspect2"]),
            atol=1e-10,
        )
    gpu = conflicts("gpu")
    sw = conflicts("sw")
    shared = set(gpu) & set(sw)
    if shared:
        print(
            "both",
            len(shared),
            max(sorted(shared), key=lambda item: abs(item[1][-1] - item[2][-1])),
        )
    rows = list(analyze())
    with (OUT / "warp.csv").open("w", newline="") as file:
        writer = csv.DictWriter(file, fieldnames=rows[0].keys())
        writer.writeheader()
        writer.writerows(rows)
    for device in ("gpu", "sw"):
        print(device, "max displacement / RGBA MAE / outside pixels", *MODES)
        for w, h in CASES:
            print(
                f"{w}x{h}",
                *(
                    f"{r['max_px']:.2f}/{r['mae']:.2f}/{r['outside']}"
                    for r in rows
                    if r["device"] == device and r["w"] == w and r["h"] == h
                ),
            )
