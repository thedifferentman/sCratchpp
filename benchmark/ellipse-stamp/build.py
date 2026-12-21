"""One-stamp, constant-sum ellipse costumes for independent sCr++ test projects."""

import json
import math
import subprocess
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build/ellipse-stamp"
# Center, two radii, counterclockwise rotation in degrees.
CASES = [
    (-122, 100, 109, 66, 0),
    (69, 102, 70, 41, 32),
    (185, 100, 29, 68, -12),
    (0, -2, 230, 14, 0),
    (-152, -99, 74, 39, -20),
    (-28, -93, 31, 31, 0),
    (43, -97, 21, 38, 0),
    (112, -88, 30, 12, 42),
    (186, -89, 24, 19, 0),
    (80, -144, 117, 2, 0),
    (80, -157, 117, 1, 0),
    (80, -170, 117, 4, 0),
]
BASE = 256


def write_costumes(project, k):
    rows = []
    for i in range(k + 1):
        # Arithmetic midpoint of each geometric interval in 1+b/a.
        c = (2 ** (i / k) + 2 ** ((i + 1) / k)) / 2 if i < k else 2
        rx = BASE / c
        ry = BASE - rx
        w, h = 2 * math.ceil(rx + 1), 2 * math.ceil(ry + 1)
        svg = (
            f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">'
            f'<ellipse cx="{w // 2}" cy="{h // 2}" rx="{rx:.10f}" ry="{ry:.10f}" fill="#2355ee"/></svg>'
        )
        (project / "resources" / f"e{i}.svg").write_text(svg)
        rows.append(f'[[costumes]]\nfile="e{i}.svg"\n')
    return "".join(rows)


def build(k, alpha, batches):
    name = f"e{k}-{alpha}" + (f"-x{batches}" if batches > 1 else "")
    project = OUT / name
    for sub in ["resources", "src"]:
        (project / sub).mkdir(parents=True, exist_ok=True)
    manifest = """version=1
[package]
name="ellipsestudy"
version="0.1.0"
[turbowarp]
high_quality_pen=true
remove_limits=true
"""
    (project / "sCrpp.toml").write_text(manifest + write_costumes(project, k))
    source = r"""#include <scratch.hpp>

// Coordinates and radii in stage units. Positive rotation is counterclockwise.
// Costume 1 is blank. The ratio bins begin at 2, followed by an exact circle.
__attribute__((noinline))
void ellipse(int x, int y, int rx, int ry, int degrees) {
    asm volatile(R"asm(
      control_if CONDITION=(operator_and OPERAND1=(operator_gt OPERAND1=%2 OPERAND2=0) OPERAND2=(operator_gt OPERAND1=%3 OPERAND2=0)) SUBSTACK=%{
        data_setvariableto VARIABLE="sum" VALUE=(operator_add NUM1=%2 NUM2=%3);
        data_setvariableto VARIABLE="major" VALUE=%2;
        data_setvariableto VARIABLE="heading" VALUE=(operator_subtract NUM1=90 NUM2=%4);
        control_if CONDITION=(operator_gt OPERAND1=%3 OPERAND2=%2) SUBSTACK=%{
          data_setvariableto VARIABLE="major" VALUE=%3;
          data_changevariableby VARIABLE="heading" VALUE=-90;
        %};
        data_setvariableto VARIABLE="bin" VALUE=@BINS@;
        control_if CONDITION=(operator_gt OPERAND1=(operator_mathop OPERATOR="abs" NUM=(operator_subtract NUM1=%2 NUM2=%3)) OPERAND2=0) SUBSTACK=%{
          data_setvariableto VARIABLE="bin" VALUE=(operator_mathop OPERATOR="floor" NUM=(operator_multiply NUM1=@FACTOR@ NUM2=(operator_mathop OPERATOR="ln" NUM=(operator_divide NUM1=(data_variable VARIABLE="sum") NUM2=(data_variable VARIABLE="major")))));
        %};
        looks_switchcostumeto COSTUME=(operator_add NUM1=2 NUM2=(data_variable VARIABLE="bin"));
        looks_setsizeto SIZE=(operator_multiply NUM1=@SCALE@ NUM2=(data_variable VARIABLE="sum"));
        motion_pointindirection DIRECTION=(data_variable VARIABLE="heading");
        motion_gotoxy X=%0 Y=%1;
        pen_stamp;
      %};
    )asm" : : "r"(x), "r"(y), "r"(rx), "r"(ry), "r"(degrees) : "memory");
}

int main() {
    scratch::pen_up();
    scratch::clear();
    asm volatile(R"asm(looks_seteffectto EFFECT="GHOST" VALUE=@GHOST@;)asm" ::: "memory");
    int batches;
    asm volatile("operator_add NUM1=@COUNT@ NUM2=0" : "=r"(batches));
    for(int i=0;i<batches;++i) {
"""
    for key, val in {
        "BINS": k,
        "FACTOR": k / math.log(2),
        "SCALE": 100 / BASE,
        "GHOST": 100 - alpha * 100 / 255,
        "COUNT": batches,
    }.items():
        source = source.replace("@" + key + "@", str(val))
    for case in CASES:
        source += "        ellipse(" + ", ".join(map(str, case)) + ");\n"
    (project / "src/main.cpp").write_text(source + "    }\n}\n")
    subprocess.run(["scrate", "build"], cwd=project, check=True)
    sb = project / "build/project.sb3"
    with zipfile.ZipFile(sb) as z:
        data = json.loads(z.read("project.json"))
    print(
        name,
        sum(len(t["blocks"]) for t in data["targets"]),
        sb.stat().st_size,
        flush=True,
    )


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "cases.json").write_text(json.dumps(CASES))
    for k in (64, 128, 208):
        build(k, 128, 1)
        build(k, 128, 8)
    build(208, 255, 1)
