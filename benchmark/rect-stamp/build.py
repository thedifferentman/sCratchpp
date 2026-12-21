"""Build axis-aligned sCr++ rectangle kernels for the shared WebGL runner."""

import importlib.util
import json
import subprocess
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build" / "rect-stamp"
spec = importlib.util.spec_from_file_location(
    "asm_generator", ROOT / "benchmark/triangle-stamp/build.py"
)
asm = importlib.util.module_from_spec(spec)
spec.loader.exec_module(asm)
expr, put, branch = asm.expr, asm.put, asm.branch
# Lower left corner, width, height. All integer edges lie on pixel boundaries.
CASES = [
    (-226, 34, 199, 130),
    (-15, 34, 68, 130),
    (68, 34, 130, 130),
    (211, 34, 13, 130),
    (-226, -26, 325, 48),
    (114, -26, 110, 48),
    (-226, -82, 450, 42),
    (-226, -151, 160, 55),
    (-50, -151, 103, 55),
    (69, -151, 55, 55),
    (139, -126, 31, 19),
    (189, -127, 17, 29),
]
MODES = ["binary", "greedy", "frame", "triangle", "scan"]


def until(test, body):
    return (
        "control_repeat_until CONDITION=" + expr(test) + " SUBSTACK=%{" + body + "%};"
    )


def move(x, y):
    return "motion_gotoxy X=" + expr(x) + " Y=" + expr(y) + ";"


def stamp():
    # Costume 1 is the generated blank, 2..11 have aspect ratios 1..512.
    return (
        "looks_switchcostumeto COSTUME=" + expr("i+2") + ";"
        "looks_setsizeto SIZE=" + expr("longer*100/512") + ";"
        "motion_pointindirection DIRECTION="
        + expr("180-90*horizontal")
        + ";"
        + move("x+sw/2", "y+sh/2")
        + "pen_stamp;"
    )


def greedy():
    # Remove the largest power-of-two multiple of the current short side.
    # A pair of steps reduces the larger dimension by at least half.
    step = branch(
        "h>w",
        put(horizontal="0", short="w", limit="h"),
        put(horizontal="1", short="h", limit="w"),
    )
    step += put(longer="short", i="0")
    step += until("2*longer>limit", put(longer="2*longer", i="i+1"))
    step += branch(
        "horizontal==1", put(sw="longer", sh="short"), put(sw="short", sh="longer")
    )
    step += stamp()
    step += branch("horizontal==1", put(x="x+sw", w="w-sw"), put(y="y+sh", h="h-sh"))
    return until("w==0 or h==0", step)


def binary():
    # Keep original short side; quantize the aspect ratio in steps of 1/512.
    code = branch(
        "h>w", put(axis="0", base="w", limit="h"), put(axis="1", base="h", limit="w")
    )
    code += (
        'data_setvariableto VARIABLE="units" VALUE=(operator_round NUM='
        + expr("limit*512/base")
        + ");"
    )
    code += put(bit="131072", k="8")
    piece = put(span="bit*base/512", i="abs(k)")
    piece += branch("axis==1", put(sw="span", sh="base"), put(sw="base", sh="span"))
    piece += branch(
        "k<0",
        put(horizontal="1-axis", longer="base"),
        put(horizontal="axis", longer="span"),
    )
    piece += stamp() + put(units="units-bit", x="x+axis*span", y="y+(1-axis)*span")
    return code + until(
        "units==0", branch("units>bit-1", piece) + put(bit="bit/2", k="k-1")
    )


def frame():
    # First stroke is a capsule. Subsequent four-stroke frames use r/4.
    code = branch("h>w", put(r="w/2"), put(r="h/2"))

    def setup():
        return (
            "pen_setPenSizeTo SIZE="
            + expr("2*r")
            + ";"
            + put(offset="0")
            + branch("r==0.5 or r==1.5", put(offset="0.5"))
            + put(
                left="x+r-offset",
                right="x+w-r-offset",
                bottom="y+r-offset",
                top="y+h-r-offset",
            )
            + move("left", "bottom")
            + "pen_penDown;"
        )

    code += setup() + move("right", "top") + "pen_penUp;"
    return code + until(
        "r<0.251",
        put(r="r/4")
        + setup()
        + move("right", "bottom")
        + move("right", "top")
        + move("left", "top")
        + move("left", "bottom")
        + "pen_penUp;",
    )


def scan(alpha):
    # A one-pixel Scratch stroke receives a (+0.5,+0.5) renderer offset.
    body = move("x", "y")
    if alpha != 255:
        body += 'pen_setPenColorParamTo COLOR_PARAM="transparency" VALUE=100;'
    body += "pen_penDown;"
    if alpha != 255:
        body += f'pen_setPenColorParamTo COLOR_PARAM="transparency" VALUE={100 - alpha * 100 / 255};'
    body += move("x+w-1", "y") + "pen_penUp;" + put(y="y+1")
    return (
        "pen_setPenSizeTo SIZE=1;control_repeat TIMES="
        + expr("h")
        + " SUBSTACK=%{"
        + body
        + "%};"
    )


def build(mode, alpha, batches):
    name = f"{mode}-{alpha}" + (f"-x{batches}" if batches > 1 else "")
    project = OUT / name
    for d in ("resources", "src"):
        (project / d).mkdir(parents=True, exist_ok=True)
    manifest = """version=1
[package]
name="rectstudy"
version="0.1.0"
[turbowarp]
high_quality_pen=true
remove_limits=true
"""
    src = "#include <scratch.hpp>\n"
    setup = ""
    rgb = (alpha << 24) | 0x2355EE
    if mode == "triangle":
        manifest += '[dependencies]\ntriangle={path="../../../include/triangle",version="0.1.1"}\n'
        src += "#include <triangle/triangle.hpp>\n"
    else:
        if mode in ("binary", "greedy"):
            for k in range(10):
                h = 512 >> k
                svg = (
                    f'<svg xmlns="http://www.w3.org/2000/svg" width="512" height="{h}" viewBox="0 0 512 {h}">'
                    f'<rect width="512" height="{h}" fill="#2355ee"/></svg>'
                )
                (project / "resources" / f"r{k}.svg").write_text(svg)
                manifest += f'[[costumes]]\nfile="r{k}.svg"\n'
            setup = f'looks_seteffectto EFFECT="GHOST" VALUE={100 - alpha * 100 / 255};'
        else:
            setup = f"pen_setPenColorToColor COLOR={rgb};"
        kernel = "".join(
            f'data_setvariableto VARIABLE="{v}" VALUE=%{i};'
            for i, v in enumerate("xywh")
        )
        kernel += {
            "binary": binary,
            "greedy": greedy,
            "frame": frame,
            "scan": lambda: scan(alpha),
        }[mode]()
        src += "__attribute__((noinline)) void draw(int x,int y,int w,int h){\n"
        src += (
            "asm volatile("
            + json.dumps(kernel)
            + ' : : "r"(x),"r"(y),"r"(w),"r"(h) : "memory");}\n'
        )
    src += "int main(){scratch::pen_up();scratch::clear();\n"
    if setup:
        src += "asm volatile(" + json.dumps(setup) + ' ::: "memory");\n'
    src += f'int batches;asm volatile("operator_add NUM1={batches} NUM2=0" : "=r"(batches));\n'
    src += "for(int j=0;j<batches;++j){\n"
    for x, y, w, h in CASES:
        if mode == "triangle":
            src += f"scratch::triangle::draw({x},{y},{x + w},{y},{x + w},{y + h},{rgb}u);\n"
            src += f"scratch::triangle::draw({x},{y},{x},{y + h},{x + w},{y + h},{rgb}u);\n"
        else:
            src += f"draw({x},{y},{w},{h});\n"
    src += "}}\n"
    (project / "sCrpp.toml").write_text(manifest)
    (project / "src/main.cpp").write_text(src)
    subprocess.run(["scrate", "build"], cwd=project, check=True)
    sb = project / "build/project.sb3"
    data = json.loads(zipfile.ZipFile(sb).read("project.json"))
    print(
        name,
        sum(len(t["blocks"]) for t in data["targets"]),
        sb.stat().st_size,
        flush=True,
    )


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "cases.json").write_text(json.dumps(CASES))
    for mode in MODES:
        for alpha in (128, 255):
            for batches in (1, 8):
                build(mode, alpha, batches)
