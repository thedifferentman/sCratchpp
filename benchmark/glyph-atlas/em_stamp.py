"""Test independent SB3s with one interleaved costume at several physical sizes."""

import json
import shutil
import subprocess
import zipfile

from physical_em import BANK, DEMO, OUT, asset, demo


def build(p, d, auto=False):
    # The fixed-q timing test measures drawing alone. In the auto test
    # q comes only from the unmodified red/cyan probe in the demo.
    tag = "em-auto" if auto else f"em-{p}-step{d}"
    dest = OUT / tag
    src = dest / "src"
    res = dest / "resources"
    src.mkdir(parents=True, exist_ok=True)
    res.mkdir(exist_ok=True)
    manifest = (DEMO / "sCrpp.toml").read_text().split("[[lists]]")[0]
    if auto:
        for file in ["stripe.png", "dot.png", "tree.txt"]:
            shutil.copyfile(DEMO / "resources" / file, res / file)
            manifest += (
                '[[lists]]\nfile="tree.txt"\nreadonly=true\n'
                if file.endswith("txt")
                else f'[[costumes]]\nfile="{file}"\nbitmap=true\n'
            )
    manifest += '[[costumes]]\nfile="em.png"\nbitmap=true\n'
    (dest / "sCrpp.toml").write_text(manifest)
    shutil.copyfile(asset(p), res / "em.png")
    code = "#include <scratch.hpp>\n"
    if auto:
        code = (DEMO / "src/main.cpp").read_text().split(
            '        data_setvariableto VARIABLE="digits"'
        )[0] + '    )asm" ::: "memory");\n}\n'
    code += """
int main(){
    scratch::pen_up();
    scratch::point_in_direction(90);
    @CAL@
    asm volatile(R"asm(
        looks_hide;
        pen_clear;
        looks_switchcostumeto COSTUME=@PAGE@;
        looks_setsizeto SIZE=(operator_divide NUM1=200 NUM2=(operator_multiply NUM1=@PITCH@ NUM2=(data_variable VARIABLE="q")));
        data_setvariableto VARIABLE="slot" VALUE=0;
        control_repeat TIMES=@COUNT@ SUBSTACK=%{
          data_setvariableto VARIABLE="dx" VALUE=(operator_divide NUM1=(operator_subtract NUM1=@MID@ NUM2=(operator_mod NUM1=(data_variable VARIABLE="slot") NUM2=32)) NUM2=@PITCH@);
          data_setvariableto VARIABLE="dy" VALUE=(operator_divide NUM1=(operator_subtract NUM1=@MID@ NUM2=(operator_mathop OPERATOR="floor" NUM=(operator_divide NUM1=(data_variable VARIABLE="slot") NUM2=32))) NUM2=@PITCH@);
          data_setvariableto VARIABLE="px" VALUE=(operator_add NUM1=@LEFT@ NUM2=(operator_multiply NUM1=@CELL@ NUM2=(operator_mod NUM1=(data_variable VARIABLE="slot") NUM2=@COLS@)));
          data_setvariableto VARIABLE="py" VALUE=(operator_subtract NUM1=@TOP@ NUM2=(operator_multiply NUM1=@CELL@ NUM2=(operator_mathop OPERATOR="floor" NUM=(operator_divide NUM1=(data_variable VARIABLE="slot") NUM2=@COLS@))));
          motion_gotoxy X=(operator_divide NUM1=(operator_add NUM1=(data_variable VARIABLE="px") NUM2=(data_variable VARIABLE="dx")) NUM2=(data_variable VARIABLE="q"))
                        Y=(operator_divide NUM1=(operator_subtract NUM1=(data_variable VARIABLE="py") NUM2=(data_variable VARIABLE="dy")) NUM2=(data_variable VARIABLE="q"));
          pen_stamp;
          data_changevariableby VARIABLE="slot" VALUE=1;
        %};
    )asm" ::: "memory");
}
"""
    cols, rows, cell = (20, 15, 44) if auto else (40, 24, 24)
    for k, v in {
        "CAL": "calibrate();"
        if auto
        else 'asm volatile(R"asm(data_setvariableto VARIABLE="q" VALUE=2;)asm" ::: "memory");',
        "PAGE": 4 if auto else 2,
        "PITCH": 32 * d,
        "MID": 15.5 if d % 2 else 31.5,
        "COUNT": cols * rows,
        "LEFT": -(cols - 1) * cell // 2,
        "TOP": (rows - 1) * cell // 2,
        "CELL": cell,
        "COLS": cols,
    }.items():
        code = code.replace("@" + k + "@", str(v))
    (src / "main.cpp").write_text(code)
    subprocess.run(["scrate", "build"], cwd=dest, check=True)
    with zipfile.ZipFile(dest / "build/project.sb3") as f:
        print(
            tag,
            sum(
                len(t["blocks"]) for t in json.loads(f.read("project.json"))["targets"]
            ),
        )


if __name__ == "__main__":
    BANK.mkdir(exist_ok=True)
    demo.OUT = BANK
    for d in (1, 2, 3, 4):
        build(18 * d, d)
    build(36, 1, True)
