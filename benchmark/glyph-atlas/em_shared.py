"""A single physical-em bank, sixteen runtime logical sizes, one calibration."""

import json
import shutil
import subprocess
import zipfile

import numpy as np
from physical_em import BANK, DEMO, OUT, QS, SIZES, asset, choose
from PIL import Image

levels = choose(0.05, SIZES.max() * QS.max())
dest = OUT / "em-shared"


def build():
    res = dest / "resources"
    res.mkdir(parents=True, exist_ok=True)
    (dest / "src").mkdir(exist_ok=True)
    BANK.mkdir(exist_ok=True)
    manifest = (DEMO / "sCrpp.toml").read_text().split("[[lists]]")[0]
    for f in ["tree.txt", "stripe.png", "dot.png"]:
        shutil.copyfile(DEMO / "resources" / f, res / f)
    # Half-pixel decision boundaries. A tie selects the lower em.
    (res / "map.txt").write_text(
        "".join(f"{4 + np.argmin(abs(levels - (i + 0.5) / 2))}\n" for i in range(206))
    )
    for name in ("tree", "map"):
        manifest += f'[[lists]]\nfile="{name}.txt"\nreadonly=true\n'
    for f in ["stripe.png", "dot.png"] + [asset(p).name for p in levels]:
        if f.startswith("em"):
            shutil.copyfile(BANK / f, res / f)
        manifest += f'[[costumes]]\nfile="{f}"\nbitmap=true\n'
    (dest / "sCrpp.toml").write_text(manifest)
    code = (DEMO / "src/main.cpp").read_text().split(
        '        data_setvariableto VARIABLE="digits"'
    )[0] + '    )asm" ::: "memory");\n}\n'
    code += """
int main(){
    scratch::pen_up();
    scratch::point_in_direction(90);
    calibrate();
    asm volatile(R"asm(
        pen_clear;
        looks_setsizeto SIZE=(operator_divide NUM1=6.25 NUM2=(data_variable VARIABLE="q"));
        data_setvariableto VARIABLE="em" VALUE=9;
        data_setvariableto VARIABLE="y" VALUE=156;
        control_repeat TIMES=16 SUBSTACK=%{
            data_setvariableto VARIABLE="threshold" VALUE=(operator_divide NUM1=(operator_multiply NUM1=(data_variable VARIABLE="em") NUM2=(data_variable VARIABLE="width")) NUM2=240);
            looks_switchcostumeto COSTUME=(operator_add NUM1=0 NUM2=(data_itemoflist LIST="print::map" INDEX=(operator_mathop OPERATOR="ceiling" NUM=(data_variable VARIABLE="threshold"))));
            data_setvariableto VARIABLE="py" VALUE=(operator_round NUM=(operator_multiply NUM1=(data_variable VARIABLE="y") NUM2=(data_variable VARIABLE="q")));
            data_setvariableto VARIABLE="i" VALUE=0;
            control_repeat TIMES=16 SUBSTACK=%{
                data_setvariableto VARIABLE="slot" VALUE=(operator_mod NUM1=(operator_multiply NUM1=137 NUM2=(data_variable VARIABLE="i")) NUM2=960);
                data_setvariableto VARIABLE="dx" VALUE=(operator_divide NUM1=(operator_subtract NUM1=15.5 NUM2=(operator_mod NUM1=(data_variable VARIABLE="slot") NUM2=32)) NUM2=32);
                data_setvariableto VARIABLE="dy" VALUE=(operator_divide NUM1=(operator_subtract NUM1=15.5 NUM2=(operator_mathop OPERATOR="floor" NUM=(operator_divide NUM1=(data_variable VARIABLE="slot") NUM2=32))) NUM2=32);
                data_setvariableto VARIABLE="px" VALUE=(operator_round NUM=(operator_multiply NUM1=(operator_subtract NUM1=(data_variable VARIABLE="i") NUM2=7.5) NUM2=(operator_multiply NUM1=(operator_add NUM1=3 NUM2=(data_variable VARIABLE="em")) NUM2=(data_variable VARIABLE="q"))));
                motion_gotoxy X=(operator_divide NUM1=(operator_add NUM1=(data_variable VARIABLE="px") NUM2=(data_variable VARIABLE="dx")) NUM2=(data_variable VARIABLE="q"))
                              Y=(operator_divide NUM1=(operator_subtract NUM1=(data_variable VARIABLE="py") NUM2=(data_variable VARIABLE="dy")) NUM2=(data_variable VARIABLE="q"));
                pen_stamp;
                data_changevariableby VARIABLE="i" VALUE=1;
            %};
            data_changevariableby VARIABLE="y" VALUE=(operator_subtract NUM1=-4 NUM2=(data_variable VARIABLE="em"));
            data_changevariableby VARIABLE="em" VALUE=1;
        %};
    )asm" ::: "memory");
}
"""
    (dest / "src/main.cpp").write_text(code)
    subprocess.run(["scrate", "build"], cwd=dest, check=True)
    with zipfile.ZipFile(dest / "build/project.sb3") as z:
        print(
            sum(len(t["blocks"]) for t in json.loads(z.read("project.json"))["targets"])
        )


def check(q):
    a = 255 - np.asarray(Image.open(OUT / f"{q}x/em-shared.png"), dtype=float)[:, :, 0]
    ref = np.zeros_like(a)
    y = 156
    for em in SIZES:
        p = levels[np.argmin(abs(levels - em * q))]
        tile = np.asarray(Image.open(asset(p)))[:, :, 3]
        r = tile.shape[0] // 64
        for i in range(16):
            j = i * 137 % 960
            cx = int(240 * q + np.floor(0.5 + (i - 7.5) * (em + 3) * q))
            cy = int(180 * q - np.floor(0.5 + y * q))
            dst = ref[cy - r : cy + r, cx - r : cx + r]
            v = tile[j // 32 :: 32, j % 32 :: 32] / 255
            dst[:] = dst * (1 - v) + v * (255 - 18)
        y -= em + 4
    print(
        q,
        "wrong pixels",
        (abs(a - ref) > 1.5).sum(),
        "ink delta",
        abs(a - ref).sum() / ref.sum(),
    )
    assert abs(a - ref).max() < 1.5


if __name__ == "__main__":
    import sys

    if "--check" in sys.argv:
        for q in (1, 2, 2.5, 3, 4):
            check(q)
    else:
        build()
