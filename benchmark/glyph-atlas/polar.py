"""Use a fixed pixelate grid followed by whirl and fisheye to address glyphs."""

import json
import sys

import numpy as np
from physical_em import OUT, WALL
from PIL import Image, ImageDraw, ImageFont

HERE = OUT / "polar"
FONT = OUT / "font-check/SourceHanSansSC-Regular.otf"
GRID = 26
CELL = 18
EM = 18
CAPACITY = {2048: 600, 4096: 2200}
GUARD = 0.004


def samples(side, whirl, eye, x, y):
    # x, y are signed distances from the grid centre, measured in radii.
    r = np.hypot(x, y)
    a = np.deg2rad(whirl) * np.maximum(1 - r, 0) ** 2
    s, c = np.sin(a), np.cos(a)
    factor = np.minimum(1, r) ** (eye / 100) * (side / 2)
    return side / 2 + (x * c - y * s) * factor, side / 2 + (y * c + x * s) * factor


def masks(count, em=EM, cell=CELL):
    chars = [c for c, *_ in WALL]
    all_han = (
        bytes([a, b]).decode("gb2312", errors="ignore")
        for a in range(176, 248)
        for b in range(161, 255)
    )
    chars = list(dict.fromkeys(chars + [c for c in all_han if c]))[:count]
    assert len(chars) == count
    f = ImageFont.truetype(str(FONT), 6 * em, layout_engine=ImageFont.Layout.BASIC)
    a = np.zeros((count, cell, cell), np.uint8)
    for j, c in enumerate(chars):
        m = Image.new("L", (6 * cell + 24,) * 2)
        ImageDraw.Draw(m).text(
            (3 * cell + 12 - 3 * em, 3 * cell + 12 + round(2.28 * em)),
            c,
            font=f,
            anchor="ls",
            fill=255,
        )
        v = np.asarray(m)[12:-12, 12:-12]
        assert v.sum() == np.asarray(m).sum(), (c, m.getbbox())
        a[j] = v.reshape(cell, 6, cell, 6).mean((1, 3)).round()
    return a


def addresses(side, params):
    # Predict hardware, then also allow the rotation measured on SwiftShader.
    g = (np.arange(GRID) + 0.5) * 2 / GRID - 1
    x, y = np.meshgrid(g, g)
    w, e = np.array(params).T[:, :, None, None]
    yield samples(side, w, e, x, y)
    raw = np.fromfile(HERE / "rotation.bin", np.uint8).reshape(1441, 16, 16, 2, 4)
    xy = (raw[..., :3] @ [65536.0, 256.0, 1.0] + 0.5) / 2**22 - 1
    u, v = xy[w.ravel().astype(int) + 720, :13, :13].transpose(3, 0, 1, 2)
    radius = side * 0.5 * np.minimum(1, np.hypot(u, v)) ** (e / 100)
    uv = (u + 1j * v) * radius
    z = np.zeros((len(params), GRID, GRID), complex)
    for i in range(4):
        z[:, 13:, 13:] = uv
        z = 1j * np.rot90(z, -1, axes=(1, 2))
    yield side / 2 + z.real, side / 2 + z.imag


def pack(side, params, mask, path):
    pad = (GRID - CELL) // 2
    expected = np.pad(mask, ((0, 0), (pad, pad), (pad, pad)))
    img = np.zeros((side, side), np.uint8)
    y, x = np.indices((GRID, GRID)) + 0.5 - GRID / 2
    inside = np.hypot(x, y) < GRID / 2
    for u, v in addresses(side, params):
        a = expected[:, inside]
        for du in [-GUARD, GUARD]:
            for dv in [-GUARD, GUARD]:
                img[
                    (v[:, inside] + dv).astype(int), (u[:, inside] + du).astype(int)
                ] = a
    for u, v in addresses(side, params):
        for du in [-GUARD, GUARD]:
            for dv in [-GUARD, GUARD]:
                assert np.array_equal(
                    img[(v + dv).astype(int), (u + du).astype(int)], expected
                )
    data = Image.fromarray(img)
    data.putpalette([18, 62, 68] * 256)
    data.save(path, transparency=bytes(range(256)))


if __name__ == "__main__":
    side = int(sys.argv[1])
    count = CAPACITY[side]
    params = np.loadtxt(HERE / f"small{side}.txt")[:count]
    assert len(params) == count
    (HERE / f"{side}.json").write_text(json.dumps(params.tolist()))
    mask = masks(count)
    (HERE / f"{side}.bin").write_bytes(mask.tobytes())
    pack(side, params, mask, HERE / f"{side}.png")
