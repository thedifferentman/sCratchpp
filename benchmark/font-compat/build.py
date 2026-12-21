"""Build the production font modes and the original direct-position baseline."""

import json
import math
import sys
import zipfile
from pathlib import Path
from unittest.mock import patch

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build/font-compat"
sys.path.insert(0, str(ROOT / "tools"))
import scrate_build
import scrate_shapes as shapes
from scrate_shapes import fonts
from scrate_shapes.blocks import branch, move, put, repeat, switch, transform

MANIFEST = """version=1
[package]
name="compat"
[dependencies]
shapes={path="../../../include/shapes",version="0.1.1"}
[turbowarp]
high_quality_pen=false
offscreen_sprites=false
remove_limits=false
[shapes.font]
preset="standard"
charset="gb2312"
"""
SOURCE = """#include <shapes/shapes.hpp>
using namespace scratch::shapes;
int main() {
    init(480);
    text(-215,145,32,"汉字图章  Shapes  0123",0x002e66);
    text(-215,99,24,"春眠不觉晓，处处闻啼鸟。",{0x184a74,220});
    text(-215,58,18,"白日依山尽，黄河入海流。",0x005294);
    text(-215,20,16,"大小与旋转  ABC xyz  0123456789",0x006f80);
    text(-215,-14,12,"敏捷的棕色狐狸跳过懒狗。Hello, Scratch!",0x095463);
    text(-215,-43,9,"小字号 123 ABC 测试  ! ? + - * /",0x003050);
    for (int row=0;row<6;++row)
        text(-215,-71-16*row,12,"一二三四五六七八九十天地玄黄宇宙洪荒日月盈昃辰宿列张寒来暑往秋收冬藏",0x005278);
}
"""


def direct_position():
    # Only the historical reference uses fractional sprite coordinates.
    return branch(
        "not active==page",
        switch("page") + transform(90, "200/(zoom*k)") + put(active="page"),
    ) + move("(px+(mid-slot%k)/k)/zoom", "(py-(mid-floor(slot/k)%k)/k)/zoom")


def build(mode):
    folder = OUT / mode
    (folder / "src").mkdir(exist_ok=True, parents=True)
    source = (
        SOURCE.replace("init(480)", "init()") if mode.startswith("auto") else SOURCE
    )
    (folder / "src/main.cpp").write_text(source, encoding="utf8")
    manifest = folder / "sCrpp.toml"
    config = MANIFEST
    if mode in ("autosafe", "compat"):
        config += 'mode="compat"\n'
    manifest.write_text(config, encoding="utf8")
    if mode.endswith("direct"):
        with (
            patch.object(fonts, "atlas_center", return_value=None),
            patch.object(fonts, "position_glyph", direct_position),
        ):
            sb = scrate_build.build_project(manifest, offline=True)["project"]
    else:
        sb = scrate_build.build_project(manifest, offline=True)["project"]
    with zipfile.ZipFile(sb) as z:
        data = json.loads(z.read("project.json"))
    print(mode, sum(len(t["blocks"]) for t in data["targets"]), sb.stat().st_size)


def grids(pack):
    """Probe several pitches on one page of real glyphs at two sizes."""
    import numpy as np

    params = []
    source = OUT / "lever/build/generated/shapes/resources"
    for p in (12, 32):
        n = 2 * math.ceil(0.56 * p + 1)
        with Image.open(next(source.glob(f"atlas-*-k87-{p}-0.png"))) as im:
            cells = (
                np.array(im)
                .reshape(n, 87, n, 87)
                .transpose(1, 3, 0, 2)
                .reshape(-1, n, n)
            )
            palette = im.getpalette()
        for k in (8, 15, 16, 17, 24, 31, 32, 64):
            tiled = (
                cells[: k * k]
                .reshape(k, k, n, n)
                .transpose(2, 0, 3, 1)
                .reshape(n * k, n * k)
            )
            page = Image.fromarray(tiled)
            page.putpalette(palette)
            name = f"a{p}_{k}.png"
            page.save(pack.folder / name, transparency=bytes(range(256)))
            params.append([pack.next, k, n, k * k, p])
            pack.costume(name, center=fonts.atlas_center(n, k), bitmap=True)
    return params


def sweep(mode):
    # Use production assets and positioning, bypassing text layout so that
    # every mask can be compared in a grid of non-overlapping cells.
    folder = OUT / mode
    (folder / "src").mkdir(exist_ok=True, parents=True)
    pack = shapes.Pack(folder, 2)
    res = pack.folder
    if mode == "small":
        params = grids(pack)
    else:
        charset = "utf8" if mode == "bmp" else "gb2312"
        files = [fonts.font_dir() / fonts.PRIMARY]
        if charset == "utf8":
            files.extend(fonts.font_dir() / f for f in fonts.FALLBACKS)
        sizes = fonts.PRESETS["standard"]
        fonts.atlas(
            pack, files, charset, sizes, "compat" if mode == "safe" else "normal"
        )
        total = len((res / "advance.txt").read_text().splitlines())
        pitches = map(int, (res / "pitches.txt").read_text().splitlines())
        bases = map(int, (res / "first.txt").read_text().splitlines())
        params = []
        for p, k, base in zip(sizes, pitches, bases, strict=True):
            n = 2 * math.ceil(0.56 * p + 1)
            for page, start in enumerate(range(0, total, k * k)):
                params.append([base + page, k, n, min(k * k, total - start), p])
    desc = (
        MANIFEST.split("[dependencies]")[0]
        + MANIFEST[MANIFEST.index("[turbowarp]") : MANIFEST.index("[shapes.font]")]
    )
    desc += '[[lists]]\nfile="params.txt"\n' + "\n".join(pack.rows[3:]) + "\n"
    (folder / "pages.json").write_text(json.dumps(params))
    (res / "params.txt").write_text("".join(f"{v}\n" for v in [*params[0][:3], 0, 5]))
    manifest = folder / "sCrpp.toml"
    manifest.write_text(desc, encoding="utf8")
    # Grid cells lie completely inside the stage. This isolated project
    # has no Shapes dependency or auxiliary travel/scale costumes.
    code = "pen_penUp;pen_clear;looks_hide;" + put(
        zoom=1, active=0, safeX=238, safeY=178
    )
    for i, name in enumerate(("page", "k", "n", "slot", "amount"), 1):
        code += f'data_setvariableto VARIABLE="__scl_sh_{name}" VALUE=(operator_add NUM1=0 NUM2=(data_itemoflist LIST="compat::params" INDEX={i}));'
    code += put(mid="(k-1)/2", cols="floor(480/n)", j=0)
    step = put(px="(j%cols+0.5)*n-240", py="180-(floor(j/cols)+0.5)*n")
    step += fonts.position_glyph() + "pen_stamp;" + put(j="j+1", slot="slot+1")
    code += repeat("amount", step)
    (folder / "src/main.cpp").write_text(
        "int main(){asm volatile(" + json.dumps(code) + ' ::: "memory");}'
    )
    scrate_build.build_project(manifest, offline=True)


if __name__ == "__main__":
    for name in sys.argv[1:] or ["direct", "lever"]:
        if name in ("sweep", "small", "bmp", "safe"):
            sweep(name)
        else:
            build(name)
