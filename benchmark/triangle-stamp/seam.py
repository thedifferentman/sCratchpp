"""Standalone seam probes. One SB3 per rendering path, shared input list."""

import json
import math
import subprocess
import sys
import zipfile

from build import CASES, LEVELS, OUT, branch, expr, kernel, put

ROOT = OUT / "seams"
PAIRS = [
    [(-211, 12), (-52, 12), (-52, 158), (-211, 158)],
    [(34, 22), (199, 41), (165, 160), (17, 125)],
    [(-220, -158), (15, -152), (-44, -95), (-183, -16)],
    [(34, -57), (119, -148), (214, -69), (149, -15)],
]
SCENES = [
    CASES,
    [
        [v for j in indices for v in quad[j]]
        for quad in PAIRS
        for indices in [(0, 1, 2), (0, 2, 3)]
    ],
]


def sprite(k, mode):
    t = math.pi / 2 ** (k + 1)
    x, y = 128 * math.cos(t), 128 * math.sin(t)
    if mode == "orig":
        w, h, ox, oy = 260, math.ceil(y) + 4, 130, 2
        path = f"M{ox} {oy} L{ox - x} {oy + y} H{ox + x} Z"
    elif k == 1:
        # Both legs land exactly on texel boundaries down to the 1/32 mip.
        w = h = 192
        ox = oy = 32
        path = "M32 32 h128 l-128 128 Z"
    else:
        # Keep the base on a texel boundary even as TurboWarp switches mips.
        w, h = 320, 64 * math.ceil((y + 48) / 64)
        ox, oy = 160, 16 * round((y + 24) / 16) - y
        path = f"M{ox} {oy} L{ox - x} {oy + y} H{ox + x} Z"
    content = f'<path fill="#2355ee" d="{path}"/>'
    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">{content}</svg>',
        ox,
        oy,
    )


def paint():
    # Inradius of a unit isosceles slice is sin(t)*cos(t)/(1+cos(t)).
    # Translate its apex opposite the bisector to keep its incenter fixed.
    # The grid-aligned legs need less bleed. Restore the actual stamp angle.
    code = branch("i==1", put(offset="0.75*pad", angle="angle-45"), put(offset="pad"))
    code += put(
        length="sqrt(u)",
        bis="sqrt(mx*mx+my*my)",
        cosine="sqrt((px-ex)*(px-ex)+(py-ey)*(py-ey))/(2*length)",
        shift="offset/cosine",
        grow="shift*(1+cosine)*2*length/bis",
    )
    code += branch("grow>limit", put(shift="shift*limit/grow", grow="limit"))
    code += "looks_setsizeto SIZE=" + expr("(length+grow)*100/128") + ";"
    code += "motion_pointindirection DIRECTION=" + expr("0-angle") + ";"
    code += (
        "motion_gotoxy X="
        + expr("ox-shift*mx/bis")
        + " Y="
        + expr("oy-shift*my/bis")
        + ";pen_stamp;"
    )
    return code


def build(mode):
    folder = ROOT / mode
    src, res = folder / "src", folder / "resources"
    src.mkdir(exist_ok=True, parents=True)
    res.mkdir(exist_ok=True)
    config = """version=1
[package]
name="seam"
[turbowarp]
high_quality_pen=true
remove_limits=true
offscreen_sprites=true
[[lists]]
file="params.txt"
readonly=true
"""
    for k in range(1, LEVELS + 1):
        svg, x, y = sprite(k, mode)
        (res / f"t{k}.svg").write_text(svg)
        config += f'[[costumes]]\nfile="t{k}.svg"\ncenter=[{x},{y}]\n'
    (folder / "sCrpp.toml").write_text(config)
    params = [128, 2, 1, len(CASES)] + [
        value for triangle in CASES for value in triangle
    ]
    (res / "params.txt").write_text("".join(f"{x}\n" for x in params))

    def read(key, index):
        return f'data_setvariableto VARIABLE="{key}" VALUE=(operator_add NUM1=0 NUM2=(data_itemoflist LIST="seam::params" INDEX={index}));'

    pre = "".join(
        read(name, i) for i, name in enumerate(["alpha", "q", "batches", "count"], 1)
    )
    if mode == "legs":
        # Empirical edge offset in physical pixels. Only change the rendered
        # slice, never feed enlarged vertices back into the decomposition.
        pre += put(pad="alpha/(2550-6.8*alpha)/q", limit="1.25/q")
    pre += 'looks_seteffectto EFFECT="GHOST" VALUE=' + expr("100-alpha*100/255") + ";"
    code = kernel(True, None if mode == "orig" else paint())
    for i in range(6):
        code = code.replace(
            "%" + str(i),
            f'(data_itemoflist LIST="seam::params" INDEX={expr("idx+" + str(i))})',
        )
    loop = "control_repeat TIMES=" + expr("batches") + " SUBSTACK=%{" + put(idx="5")
    loop += (
        "control_repeat TIMES="
        + expr("count")
        + " SUBSTACK=%{"
        + code
        + put(idx="idx+6")
        + "%};%};"
    )
    asm = "looks_hide;pen_clear;" + pre + loop
    (src / "main.cpp").write_text(
        "#include <scratch.hpp>\nint main(){scratch::pen_up();asm volatile("
        + json.dumps(asm)
        + ' ::: "memory");}\n'
    )
    subprocess.run(
        ["scrate", "build"], cwd=folder, stdout=subprocess.DEVNULL, check=True
    )
    path = folder / "build/project.sb3"
    with zipfile.ZipFile(path) as z:
        blocks = sum(
            len(t["blocks"]) for t in json.loads(z.read("project.json"))["targets"]
        )
    print(mode, blocks, path.stat().st_size, flush=True)


if __name__ == "__main__":
    ROOT.mkdir(exist_ok=True, parents=True)
    (ROOT / "scenes.json").write_text(json.dumps(SCENES))
    for m in sys.argv[1:] or ["orig", "legs"]:
        if m not in ("orig", "legs"):
            raise ValueError(m)
        build(m)
