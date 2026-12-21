"""Build and check a standalone TurboWarp polar-addressing specimen."""

import json
import shutil
import subprocess
import sys
import zipfile
from statistics import median

import numpy as np
from physical_em import DEMO, OUT
from PIL import Image
from polar import CAPACITY, CELL, EM, GRID, HERE, masks


def name(side, target):
    return f"polar-{side}-{target:g}"


def build(side, target):
    dest = OUT / name(side, target)
    src = dest / "src"
    res = dest / "resources"
    src.mkdir(exist_ok=True, parents=True)
    res.mkdir(exist_ok=True)
    manifest = (DEMO / "sCrpp.toml").read_text().split("[[lists]]")[0]
    manifest += '[[lists]]\nfile="params.txt"\nreadonly=true\n[[costumes]]\nfile="atlas.png"\nbitmap=true\n'
    (dest / "sCrpp.toml").write_text(manifest)
    params = json.loads((HERE / f"{side}.json").read_text())
    count = min(CAPACITY[side], 960)
    shift = 0.02
    (res / "params.txt").write_text(
        f"{target}\n{shift}\n4\n" + "".join(f"{w}\n{e}\n" for w, e in params)
    )
    shutil.copyfile(HERE / f"{side}.png", res / "atlas.png")
    code = f"""
#include <scratch.hpp>
int main(){{
    scratch::pen_up();
    scratch::point_in_direction(90);
    asm volatile(R"asm(
      looks_hide;
      pen_clear;
      looks_switchcostumeto COSTUME=2;
      looks_seteffectto EFFECT="PIXELATE" VALUE={5 * side / GRID};
      looks_setsizeto SIZE=(operator_multiply NUM1={100 * GRID / (side * EM)} NUM2=(data_itemoflist LIST="print::params" INDEX=1));
      data_setvariableto VARIABLE="x0" VALUE=(operator_subtract NUM1=-234 NUM2=(operator_divide NUM1=(data_itemoflist LIST="print::params" INDEX=2) NUM2=2));
      data_setvariableto VARIABLE="y0" VALUE=(operator_add NUM1=138 NUM2=(operator_divide NUM1=(data_itemoflist LIST="print::params" INDEX=2) NUM2=2));
      data_setvariableto VARIABLE="index" VALUE=(data_itemoflist LIST="print::params" INDEX=3);
      data_setvariableto VARIABLE="i" VALUE=0;
      control_repeat TIMES={count} SUBSTACK=%{{
        looks_seteffectto EFFECT="WHIRL" VALUE=(data_itemoflist LIST="print::params" INDEX=(data_variable VARIABLE="index"));
        data_changevariableby VARIABLE="index" VALUE=1;
        looks_seteffectto EFFECT="FISHEYE" VALUE=(data_itemoflist LIST="print::params" INDEX=(data_variable VARIABLE="index"));
        data_changevariableby VARIABLE="index" VALUE=1;
        motion_gotoxy X=(operator_add NUM1=(data_variable VARIABLE="x0") NUM2=(operator_multiply NUM1=12 NUM2=(operator_mod NUM1=(data_variable VARIABLE="i") NUM2=40)))
                      Y=(operator_subtract NUM1=(data_variable VARIABLE="y0") NUM2=(operator_multiply NUM1=12 NUM2=(operator_mathop OPERATOR="floor" NUM=(operator_divide NUM1=(data_variable VARIABLE="i") NUM2=40))));
        pen_stamp;
        data_changevariableby VARIABLE="i" VALUE=1;
      %}};
    )asm" ::: "memory");
}}
"""
    (src / "main.cpp").write_text(code)
    subprocess.run(["scrate", "build"], cwd=dest, check=True, stdout=subprocess.DEVNULL)
    data = dest / "build/project.sb3"
    with zipfile.ZipFile(data) as z:
        print(
            dest.name,
            data.stat().st_size,
            sum(
                len(t["blocks"]) for t in json.loads(z.read("project.json"))["targets"]
            ),
            "blocks",
        )


def check(side, target, mask):
    count = min(CAPACITY[side], 960)
    tag = name(side, target)
    folder = OUT / "2x"
    raw = np.asarray(Image.open(folder / (tag + ".png")), dtype=float)
    shot = (
        255
        - raw[72:648, :, 0]
        .reshape(24, 24, 40, 24)
        .transpose(0, 2, 1, 3)
        .reshape(960, 24, 24)[:count]
    )
    ix = np.floor((np.arange(-12, 12) + 0.52) * EM / target).astype(int) + CELL // 2
    exp = (
        np.pad(mask[:count], ((0, 0), (20, 20), (20, 20)))[
            :, ix[:, None] + 20, ix + 20
        ].astype(float)
        * 237
        / 255
    )
    bad = np.abs(shot - exp) > 1.5
    times = [json.loads(x.read_text()) for x in folder.glob(tag + "-*.json")]
    assert all(
        x["stamps"] == count and not x["errors"] and not x["glError"] for x in times
    )
    print(
        tag,
        round(median(x["median"] for x in times), 2),
        "ms",
        bad.sum(),
        "pixels",
        bad.any((1, 2)).sum(),
        "cells",
        "L1",
        np.abs(shot - exp).sum() / exp.sum() * 100,
    )
    assert not bad.any(), np.argwhere(bad)[:10]
    reference = folder / f"polar-native-{target:g}.png"
    if count == 960 and reference.exists():
        ref = 255 - np.asarray(Image.open(reference), float)[:, :, 0]
        diff = np.abs(255 - raw[:, :, 0] - ref)
        solid = ref >= 121
        lost = solid & (255 - raw[:, :, 0] <= 23)
        print(
            "relative to native, L1 %",
            100 * diff.sum() / ref.sum(),
            "lost %",
            100 * lost.sum() / solid.sum(),
        )
        if target == EM:
            assert not diff.any()


def native(target):
    from stride_stamp import write_page

    target = int(target)
    page = np.zeros((1024, 24, 24), np.uint8)
    page[:960] = masks(960, target, 24)
    img = Image.fromarray(
        page.reshape(32, 32, 24, 24).transpose(2, 0, 3, 1).reshape(768, 768)
    )
    img.putpalette([18, 62, 68] * 256)
    path = HERE / f"native{target}.png"
    img.save(path, transparency=bytes(range(256)))
    write_page(
        OUT / f"polar-native-{target}",
        [path],
        [[2, 32, 0, 32, 15.5, 15.5, 960, 40, 24, -468, 276]],
        2,
    )


if __name__ == "__main__":
    if sys.argv[1] == "--native":
        for target in sys.argv[2:]:
            native(target)
        sys.exit()
    side = int(sys.argv[1])
    verify = "--check" in sys.argv
    if verify:
        mask = masks(CAPACITY[side])
    for target in map(float, sys.argv[2 + int(verify) :]):
        if verify:
            check(side, target, mask)
        else:
            build(side, target)
