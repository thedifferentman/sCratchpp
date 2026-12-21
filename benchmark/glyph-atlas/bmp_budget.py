"""Estimate complete BMP costume sets in memory using GNU Unifont hex data."""

import gzip
import io
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image


def masks(path):
    with gzip.open(path, "rt") as f:
        chars = {
            int(s, 16): bytes.fromhex(b)
            for s, b in (line.strip().split(":") for line in f)
        }
    assert max(chars) < 65536 and 0xFFFD in chars
    ids = dict.fromkeys(chars.values())
    cells = np.zeros((len(ids), 16, 16), np.uint8)
    for i, b in enumerate(ids):
        assert len(b) in (16, 32)
        bits = np.unpackbits(np.frombuffer(b, dtype=np.uint8)).reshape(16, -1)
        cells[i, :, : bits.shape[1]] = bits
    print(len(chars), "mappings", len(ids), "distinct bitmaps + width")
    return cells


def area(cells, p):
    # Exact footprint of a destination pixel on the 16x16 bitmap.
    a = np.arange(p)[:, None] * 16
    b = np.arange(16)[None, :] * p
    weights = (
        np.maximum(0, np.minimum(a + 16, b + p) - np.maximum(a, b)).astype(np.float32)
        / 16
    )
    return (weights @ cells @ weights.T) * 255


def render(cells, levels):
    p = levels[0]
    a = area(cells, p)
    n = p + p % 2
    den = np.ones((p, p), np.float32)
    for small in levels[1:]:
        d = p // small
        assert d * small == p
        r = (d - 1) // 2
        a[:, r::d, r::d] += d * d * area(cells, small)
        den[r::d, r::d] += d * d
    mask = np.rint(a / den).astype(np.uint8)
    if p == 32 and 16 in levels:
        assert np.array_equal(mask[:, ::2, ::2], cells * 255)
    return np.pad(mask, ((0, 0), (0, n - p), (0, n - p)))


def estimate(cells, levels, k):
    size = 0
    n = levels[0] + levels[0] % 2
    pages = math.ceil(len(cells) / k**2)
    for first in range(0, len(cells), k * k):
        glyphs = render(cells[first : first + k * k], levels)
        buf = np.zeros((k * k, n, n), np.uint8)
        buf[: len(glyphs)] = glyphs
        tile = buf.reshape(k, k, n, n).transpose(2, 0, 3, 1).reshape(n * k, n * k)
        png = Image.fromarray(tile)
        png.putpalette([18, 62, 68] * 256)
        data = io.BytesIO()
        png.save(data, format="PNG", transparency=bytes(range(256)))
        size += data.tell()
    print(
        levels,
        k,
        k**2,
        n * k,
        pages,
        round(size / 2**20, 3),
        "MiB PNG",
        round(pages * (n * k) ** 2 / 2**18, 3),
        "MiB RGBA",
    )


if __name__ == "__main__":
    cells = masks(Path(sys.argv[1]))
    for levels, k in [
        ((9,), 120),
        ((12,), 120),
        ((16,), 120),
        ((24,), 120),
        ((32, 16), 100),
        ((36, 18), 100),
        ((48, 24, 16), 64),
        ((72, 36, 24, 18), 48),
    ]:
        estimate(cells, levels, k)
