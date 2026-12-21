"""Check every slot of larger interleaved PNGs in a single 1920x1440 frame."""

import json
import sys
import zipfile
from functools import cache

import numpy as np
from PIL import Image, ImageDraw
from stride import OUT, ROOT, demo, save
from stride_stamp import write_page

CHARS = "".join(
    bytes([a, b]).decode("gb2312", errors="ignore")
    for a in range(0xB0, 0xF8)
    for b in range(0xA1, 0xFF)
)
assert len(set(CHARS)) == len(CHARS) == 6763


@cache
def masks(p, n):
    font = demo.font_at(demo.SANS, p)
    result = np.zeros((len(CHARS), n, n), np.uint8)
    for i, ch in enumerate(CHARS):
        mask = Image.new("L", (n, n))
        ImageDraw.Draw(mask).text(
            (n // 2, n // 2), ch, font=font, anchor="mm", fill=255
        )
        result[i] = np.asarray(mask)
    return result


def test(spec, verify):
    k, d = map(int, spec.split("x"))
    if d == 1:
        n, cell, rx, ry = 16, 14, 0, 1
        a = masks(12, n)
        if k * k >= 2 * len(CHARS):
            a = np.concatenate([a, masks(9, n)])
    else:
        n = 84
        cell, rx, ry = {4: (24, 2, -3), 8: (14, 7, -1)}[d]
        a = masks(72, n)
    count = min(k * k, len(a))
    cols = 1920 // cell
    lines = (count + cols - 1) // cols
    assert lines * cell <= 1440
    dx, dy = -(cols - 1) * cell // 2, (lines - 1) * cell // 2
    name = "cap-" + spec
    dest = OUT / name
    if not verify:
        png = save(name, a[:count], k)
        record = [
            2,
            k,
            0,
            k * d,
            k * (d / 2 - rx) - 0.5,
            k * (d / 2 - ry) - 0.5,
            count,
            cols,
            cell,
            dx,
            dy,
        ]
        write_page(dest, [png], [record], 4)
        print(name, count, png.stat().st_size)
        return
    folder = OUT / "4x"
    results = [json.loads(f.read_text()) for f in folder.glob(name + "-*.json")]
    assert results and all(
        r["stamps"] == count and not r["glError"] and not r["errors"] for r in results
    )
    screen = (
        255
        - np.asarray(Image.open(folder / (name + ".png")), dtype=np.float32)[:, :, 0]
    )
    ref = np.zeros_like(screen)
    # Draw the complete sampled mask, including antialiased pixels that
    # extend one pixel beyond the nominal 14 px advance of small glyphs.
    half = n // 2 if d == 1 else cell // 2
    ix = n // 2 + d * np.arange(-half, half)
    y, x = ix + ry, ix + rx
    keep = (y[:, None] >= 0) & (y[:, None] < n) & (x >= 0) & (x < n)
    for j in range(count):
        cy, cx = 720 - dy + cell * (j // cols), 960 + dx + cell * (j % cols)
        region = ref[cy - half : cy + half, cx - half : cx + half]
        ink = a[j][np.clip(y, 0, n - 1)[:, None], np.clip(x, 0, n - 1)][keep]
        region[keep] += ink * (1 - region[keep] / 255)
    diff = np.abs(screen - ref * 237 / 255) > 1.5
    wrong = 0
    for j in range(count):
        cy, cx = 720 - dy + cell * (j // cols), 960 + dx + cell * (j % cols)
        wrong += int(
            diff[cy - cell // 2 : cy + cell // 2, cx - cell // 2 : cx + cell // 2].any()
        )
    with zipfile.ZipFile(dest / "build/project.sb3") as z:
        blocks = sum(
            len(t["blocks"]) for t in json.loads(z.read("project.json"))["targets"]
        )
    print(
        name,
        count,
        "slots",
        k * n,
        "dimension",
        blocks,
        "blocks",
        round(results[0]["mib"], 2),
        "MiB",
        "wrong slots",
        wrong,
        "wrong pixels",
        int((np.abs(screen - ref * 237 / 255) > 1.5).sum()),
    )


if __name__ == "__main__":
    ROOT.mkdir(exist_ok=True, parents=True)
    verify = "--check" in sys.argv
    for spec in sys.argv[1 + int(verify) :]:
        test(spec, verify)
