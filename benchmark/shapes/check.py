"""Verify the live 2x RGBA readbacks, including the semi-transparent start dot."""

import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "benchmark/triangle-stamp"))
from seam_check import CASES, PAIRS, masks


def read(path):
    base = ROOT / path / "build/project-2"
    data = json.loads(base.with_suffix(".json").read_text())
    assert data["zoom"] == 2 and data["w"] == 960 and data["h"] == 720
    return Image.open(base.with_suffix(".png")).convert("RGBA")


def check(im, x, y, rgb, alpha=255, tol=4):
    actual = im.getpixel((480 + 2 * x, 360 - 2 * y))
    expect = (rgb >> 16, (rgb >> 8) & 255, rgb & 255, alpha)
    assert max(abs(a - b) for a, b in zip(actual, expect)) <= tol, (
        x,
        y,
        actual,
        expect,
    )


im = read("build/shapes/coverage")
for x, y, color, alpha in [
    (-180, 120, 0x2355EE, 128),
    (-120, 120, 0x2355EE, 128),
    (-213, 139, 0, 0),
    (-15, 120, 0x999999, 128),
    (152, 120, 0x00FF88, 192),
    (-190, -10, 0xE14B68, 128),
    (-130, 17, 0xE14B68, 128),
    (-48, 12, 0x15905C, 128),
    (10, 12, 0x15905C, 128),
    (150, 12, 0x724ADB, 128),
    (-165, -85, 0x3682E8, 128),
    (-165, -130, 0x3682E8, 128),
    (-190, -110, 0, 0),
    (0, -120, 0xF0931D, 255),
    (
        0,
        -88,
        0,
        0,
    ),
    (150, -126, 0x5C458D, 255),
    (0, 0, 0, 0),
]:
    check(im, x, y, color, alpha)
# Shared edge and interior of the two-triangle rectangle.
errors = [
    abs(im.getpixel((x, y))[3] - 128) for y in range(258, 418) for x in range(66, 242)
]
assert sum(errors) / len(errors) < 3
im = read("build/shapes/img")
for x, y, a in [
    (-165, 85, 255),
    (0, 85, 255),
    (163, 85, 255),
    (-154, -83, 120),
    (0, -83, 200),
]:
    check(im, x, y, 0xFFFFFF, a)
check(im, 167, -83, 0)
# The wide image reaches beyond its natural width and stops short vertically.
check(im, 55, 85, 0x4C97FF)
check(im, 0, 130, 0, 0)
im = read("examples/shapes-text")
assert (
    sum(im.getpixel((x, y))[0] < 90 for x in range(208, 340) for y in range(115, 160))
    > 450
)
print("Shapes 2x geometry, transparency, text and image checks passed")

# Reuse exactly the same interior and 1.5-pixel shared-edge masks as seam.py.

for name, coords in [
    ("single", np.array(CASES).reshape(-1, 3, 2)),
    ("paired", np.array(PAIRS)),
]:
    img = np.asarray(read("build/shapes/" + name)).astype(float)
    inside, seam, d = masks(2, coords)
    err = np.abs(img[:, :, 3] - 128) / 2.55
    print(name, "inside MAE", err[inside].mean())
    assert err[inside].mean() < 0.4
    assert (img[:, :, 3][d < -1] > 10).sum() < 10
    assert np.max(abs(np.median(img[inside], axis=0) - [35, 85, 238, 128])) <= 3
    if seam is not None:
        print(name, "shared-edge MAE", err[seam].mean())
        assert err[seam].mean() < 2
