"""Stamp the same six-size page in TurboWarp, then check the actual framebuffer."""

import io
import json
import shutil
import subprocess
import sys
import zipfile
from statistics import median

import numpy as np
from physical_em import BANK, DEMO, OUT
from PIL import Image
from stride import CASES, ROOT, SIZES, extract, glyphs, metrics, prepare

# columns, rows, physical advance at Q=2
GRID = [(10, 2, 88), (20, 3, 46), (30, 3, 32), (40, 4, 24), (60, 5, 16), (66, 5, 14)]


def rows(layout):
    top = 24
    for p, (cols, lines, cell) in zip(SIZES, GRID):
        page, d, ry, rx, k, offset = layout[p]
        yield [
            page,
            k,
            offset,
            k * d,
            k * (d / 2 - rx) - 0.5,
            k * (d / 2 - ry) - 0.5,
            cols * lines,
            cols,
            cell,
            -(cols - 1) * cell // 2,
            360 - top - cell // 2,
        ]
        top += lines * cell


def build(case):
    dest = OUT / ("stride-" + case)
    layout, paths = prepare(case)
    write_page(dest, paths, list(rows(layout)), 2)


def write_page(dest, paths, records, q):
    res = dest / "resources"
    res.mkdir(parents=True, exist_ok=True)
    (dest / "src").mkdir(exist_ok=True)
    manifest = (DEMO / "sCrpp.toml").read_text().split("[[lists]]")[0]
    manifest += '[[lists]]\nfile="rows.txt"\nreadonly=true\n'
    (res / "rows.txt").write_text("".join(f"{x}\n" for row in records for x in row))
    for path in paths:
        shutil.copyfile(path, res / path.name)
        manifest += f'[[costumes]]\nfile="{path.name}"\nbitmap=true\n'
    (dest / "sCrpp.toml").write_text(manifest)
    code = """
#include <scratch.hpp>
int main(){
    scratch::pen_up();
    scratch::point_in_direction(90);
    asm volatile(R"asm(
      looks_hide;
      pen_clear;
      data_setvariableto VARIABLE="slot" VALUE=0;
      data_setvariableto VARIABLE="index" VALUE=1;
      control_repeat TIMES=@ROWS@ SUBSTACK=%{
        @ROW@
        looks_switchcostumeto COSTUME=(data_variable VARIABLE="page");
        looks_setsizeto SIZE=(operator_divide NUM1=@SCALE@ NUM2=(data_variable VARIABLE="pitch"));
        data_setvariableto VARIABLE="i" VALUE=0;
        control_repeat TIMES=(data_variable VARIABLE="count") SUBSTACK=%{
          data_setvariableto VARIABLE="glyph" VALUE=(operator_add NUM1=(data_variable VARIABLE="slot") NUM2=(data_variable VARIABLE="offset"));
          data_setvariableto VARIABLE="dx" VALUE=(operator_divide NUM1=(operator_subtract NUM1=(data_variable VARIABLE="mx") NUM2=(operator_mod NUM1=(data_variable VARIABLE="glyph") NUM2=(data_variable VARIABLE="k"))) NUM2=(data_variable VARIABLE="pitch"));
          data_setvariableto VARIABLE="dy" VALUE=(operator_divide NUM1=(operator_subtract NUM1=(data_variable VARIABLE="my") NUM2=(operator_mathop OPERATOR="floor" NUM=(operator_divide NUM1=(data_variable VARIABLE="glyph") NUM2=(data_variable VARIABLE="k")))) NUM2=(data_variable VARIABLE="pitch"));
          data_setvariableto VARIABLE="px" VALUE=(operator_add NUM1=(data_variable VARIABLE="left") NUM2=(operator_multiply NUM1=(data_variable VARIABLE="cell") NUM2=(operator_mod NUM1=(data_variable VARIABLE="i") NUM2=(data_variable VARIABLE="cols"))));
          data_setvariableto VARIABLE="py" VALUE=(operator_subtract NUM1=(data_variable VARIABLE="top") NUM2=(operator_multiply NUM1=(data_variable VARIABLE="cell") NUM2=(operator_mathop OPERATOR="floor" NUM=(operator_divide NUM1=(data_variable VARIABLE="i") NUM2=(data_variable VARIABLE="cols")))));
          motion_gotoxy X=(operator_divide NUM1=(operator_add NUM1=(data_variable VARIABLE="px") NUM2=(data_variable VARIABLE="dx")) NUM2=@Q@)
                        Y=(operator_divide NUM1=(operator_subtract NUM1=(data_variable VARIABLE="py") NUM2=(data_variable VARIABLE="dy")) NUM2=@Q@);
          pen_stamp;
          data_changevariableby VARIABLE="slot" VALUE=1;
          data_changevariableby VARIABLE="i" VALUE=1;
        %};
      %};
    )asm" ::: "memory");
}
"""
    row = "\n".join(
        f'data_setvariableto VARIABLE="{key}" VALUE=(operator_add NUM1=0 NUM2=(data_itemoflist LIST="print::rows" INDEX=(data_variable VARIABLE="index"))); data_changevariableby VARIABLE="index" VALUE=1;'
        for key in [
            "page",
            "k",
            "offset",
            "pitch",
            "mx",
            "my",
            "count",
            "cols",
            "cell",
            "left",
            "top",
        ]
    )
    code = (
        code.replace("@ROWS@", str(len(records)))
        .replace("@Q@", str(q))
        .replace("@SCALE@", f"{200 / q:g}")
    )
    (dest / "src/main.cpp").write_text(code.replace("@ROW@", row))
    subprocess.run(["scrate", "build"], cwd=dest, check=True, stdout=subprocess.DEVNULL)
    (dest / "layout.json").write_text(json.dumps(records))


def check(case):
    name = "stride-" + case
    dest = OUT / name
    data = dest / "build/project.sb3"
    with zipfile.ZipFile(data) as z:
        targets = json.loads(z.read("project.json"))["targets"]
        blocks = sum(len(t["blocks"]) for t in targets)
        sprites = next(t for t in targets if not t["isStage"])
        masks = [
            np.asarray(Image.open(io.BytesIO(z.read(c["md5ext"]))).convert("RGBA"))[
                :, :, 3
            ]
            for c in sprites["costumes"][1:]
        ]
    expected = np.zeros((720, 960), dtype=np.float32)
    j = 0
    layout = json.loads((dest / "layout.json").read_text())
    errors = []
    for p, row in zip(SIZES, layout, strict=True):
        page, k, offset, pitch, mx, my, count, cols, cell, left, top = row
        img = masks[page - 2]
        n = img.shape[0] // k
        d = pitch // k
        ry, rx = [round(d / 2 - (m + 0.5) / k) for m in (my, mx)]
        # Measure every glyph from the actual packaged PNG, even those
        # not shown at this em on the six-size performance page.
        cells = img.reshape(n, k, n, k).transpose(1, 3, 0, 2).reshape(-1, n, n)
        samples = extract(cells[offset : offset + 960], p, d, (ry, rx))
        errors.append(float(metrics(samples, glyphs(p))[0]))
        if case == "native" or (case == "fit" and p <= 12):
            assert np.array_equal(samples, glyphs(p))
        ix = n // 2 + np.arange(-cell // 2, cell // 2) * d
        yy = ix + ry
        xx = ix + rx
        valid = (yy[:, None] >= 0) & (yy[:, None] < n) & (xx >= 0) & (xx < n)
        for i in range(count):
            cy, cx = 360 - top + cell * (i // cols), 480 + left + cell * (i % cols)
            ref = expected[
                cy - cell // 2 : cy + cell // 2, cx - cell // 2 : cx + cell // 2
            ]
            ref[valid] = img[(j + offset) // k :: k, (j + offset) % k :: k][
                np.clip(yy, 0, n - 1)[:, None], np.clip(xx, 0, n - 1)
            ][valid]
            j += 1
    assert j == 960
    folder = OUT / "2x"
    actual = (
        255 - np.asarray(Image.open(folder / (name + ".png")), dtype=float)[:, :, 0]
    )
    wrong = (np.abs(actual - expected * 237 / 255) > 1.5).sum()
    print(name, "alpha L1 %", [round(e, 2) for e in errors])
    runs = [json.loads(path.read_text()) for path in folder.glob(name + "-*.json")]
    assert runs and all(
        r["stamps"] == 960 and not r["glError"] and not r["errors"] for r in runs
    )
    print(
        name,
        blocks,
        "blocks",
        data.stat().st_size,
        "bytes",
        runs[0]["mib"],
        "MiB",
        len(runs),
        "runs",
        round(median(r["median"] for r in runs), 2),
        "ms",
        wrong,
        "wrong pixels",
    )
    assert not wrong


if __name__ == "__main__":
    ROOT.mkdir(parents=True, exist_ok=True)
    BANK.mkdir(exist_ok=True)
    verify = "--check" in sys.argv
    for case in sys.argv[1 + int(verify) :] or CASES:
        (check if verify else build)(case)
