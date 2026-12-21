"""Rounded rectangle benchmarks. Coordinates use the lower left corner."""

import importlib.util
import json
import subprocess
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build/roundrect-stamp"
spec = importlib.util.spec_from_file_location(
    "rect", ROOT / "benchmark/rect-stamp/build.py"
)
rect = importlib.util.module_from_spec(spec)
spec.loader.exec_module(rect)
expr, put, branch, move, until = rect.expr, rect.put, rect.branch, rect.move, rect.until
# General, vertical, square, odd sides, capsule, small radius, zero and circle.
CASES = [
    (-226, 34, 199, 130, 26),
    (-15, 34, 68, 130, 18),
    (68, 34, 130, 130, 42),
    (211, 34, 13, 130, 6),
    (-226, -26, 325, 48, 24),
    (114, -26, 110, 48, 4),
    (-226, -82, 450, 42, 12),
    (-226, -151, 160, 55, 19),
    (-50, -151, 103, 55, 0),
    (69, -151, 55, 55, 13),
    (139, -126, 31, 19, 5),
    (189, -127, 18, 18, 9),
]
BINS = 80


def orient(deg):
    return "motion_pointindirection DIRECTION=" + expr(deg) + ";"


def size(amount):
    return "looks_setsizeto SIZE=" + expr(amount) + ";"


def stamp(x, y, deg):
    return orient(deg) + move(x, y) + "pen_stamp;"


def caps():
    # Left half of a rounded square. Rotating it 180 degrees gives the other end.
    code = (
        "looks_switchcostumeto COSTUME=(operator_add NUM1=12 NUM2=(operator_round NUM="
        + expr(f"{2 * BINS}*radius/minor")
        + "));"
    )
    code += size("minor/4")
    code += branch(
        "width>height",
        stamp("x+minor/4", "y+minor/2", "90")
        + stamp("x+width-minor/4", "y+minor/2", "270")
        + put(x="x+minor/2", w="width-minor", h="height"),
        stamp("x+minor/2", "y+minor/4", "0")
        + stamp("x+minor/2", "y+height-minor/4", "180")
        + put(y="y+minor/2", w="width", h="height-minor"),
    )
    return code + rect.greedy()


def four():
    # Four quarter disks and three disjoint rectangular bands.
    code = put(t="radius/2", cx="x+t", cy="y+t", rx="x+width-t", ry="y+height-t")
    code += "looks_switchcostumeto COSTUME=12;" + size("radius*100/256")
    code += (
        stamp("cx", "cy", "90")
        + stamp("cx", "ry", "180")
        + stamp("rx", "ry", "270")
        + stamp("rx", "cy", "0")
    )
    code += put(j="0")
    code += "control_repeat TIMES=3 SUBSTACK=%{"
    code += branch(
        "j==0",
        put(x="sx", y="sy+radius", w="width", h="height-2*radius"),
        put(
            x="sx+radius", y="sy+(j-1)*(height-radius)", w="width-2*radius", h="radius"
        ),
    )
    return code + rect.greedy() + put(j="j+1") + "%};"


def frame():
    code = put(r="minor/2")

    def start():
        return (
            "pen_setPenSizeTo SIZE="
            + expr("2*r")
            + ";"
            + put(offset="0")
            + branch("r==0.5 or r==1.5", put(offset="0.5"))
            + put(
                left="x+r-offset",
                right="x+width-r-offset",
                bottom="y+r-offset",
                top="y+height-r-offset",
            )
            + move("left", "bottom")
            + "pen_penDown;"
        )

    code += start() + move("right", "top") + "pen_penUp;"
    step = put(r="r/4") + branch("r<radius", put(r="radius"))
    step += (
        start()
        + move("right", "bottom")
        + move("right", "top")
        + move("left", "top")
        + move("left", "bottom")
        + "pen_penUp;"
    )
    return code + until("r==radius or r<0.251", step)


def scan(alpha):
    code = (
        put(j="0")
        + "pen_setPenSizeTo SIZE=1;control_repeat TIMES="
        + expr("height")
        + " SUBSTACK=%{"
    )
    code += put(d="abs(j+0.5-height/2)-(height/2-radius)", inset="0")
    code += branch("d>0", put(inset="radius-sqrt(radius*radius-d*d)"))
    code += move("x+inset", "y+j")
    if alpha != 255:
        code += 'pen_setPenColorParamTo COLOR_PARAM="transparency" VALUE=100;'
    code += "pen_penDown;"
    if alpha != 255:
        code += f'pen_setPenColorParamTo COLOR_PARAM="transparency" VALUE={100 - alpha * 100 / 255};'
    return code + move("x+width-1-inset", "y+j") + "pen_penUp;" + put(j="j+1") + "%};"


def costume(folder, name, w, h, body):
    svg = f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}"><path fill="#2355ee" d="{body}"/></svg>'
    (folder / (name + ".svg")).write_text(svg)
    return f'[[costumes]]\nfile="{name}.svg"\n'


def assets(folder, mode):
    rows = []
    for k in range(10):
        h = 512 >> k
        rows.append(costume(folder, f"r{k}", 512, h, f"M0 0H512V{h}H0Z"))
    if mode == "four":
        rows.append(
            costume(folder, "quarter", 256, 256, "M256 0V256A256 256 0 0 1 0 0Z")
        )
    else:
        for i in range(BINS + 1):
            r = 200 * i / BINS
            path = (
                f"M200 0H{r}A{r} {r} 0 0 0 0 {r}V{400 - r}A{r} {r} 0 0 0 {r} 400H200Z"
                if i
                else "M0 0H200V400H0Z"
            )
            rows.append(costume(folder, f"end{i}", 200, 400, path))
    return "".join(rows)


def build(mode, alpha, batches):
    name = f"{mode}-{alpha}" + (f"-x{batches}" if batches > 1 else "")
    project = OUT / name
    for d in ("src", "resources"):
        (project / d).mkdir(parents=True, exist_ok=True)
    manifest = """version=1
[package]
name="roundrect"
version="0.1.0"
[turbowarp]
high_quality_pen=true
remove_limits=true
"""
    kernel = "".join(
        f'data_setvariableto VARIABLE="{v}" VALUE=%{i};'
        for i, v in enumerate(["x", "y", "width", "height", "radius"])
    )
    kernel += branch("width>height", put(minor="height"), put(minor="width"))
    kernel += branch("2*radius>minor", put(radius="minor/2"))
    if mode in ("four", "caps"):
        manifest += assets(project / "resources", mode)
        setup = f'looks_seteffectto EFFECT="GHOST" VALUE={100 - alpha * 100 / 255};'
        code = caps() if mode == "caps" else put(sx="x", sy="y") + four()
        kernel += branch("radius>0", code, put(w="width", h="height") + rect.greedy())
    else:
        setup = f"pen_setPenColorToColor COLOR={(alpha << 24) | 0x2355EE};"
        kernel += frame() if mode == "frame" else scan(alpha)
    src = "#include <scratch.hpp>\n__attribute__((noinline)) void draw(int x,int y,int w,int h,int r){\n"
    src += (
        "asm volatile("
        + json.dumps(kernel)
        + ' : : "r"(x),"r"(y),"r"(w),"r"(h),"r"(r) : "memory");}\n'
    )
    src += "int main(){scratch::pen_up();scratch::clear();\n"
    src += "asm volatile(" + json.dumps(setup) + ' ::: "memory");\n'
    src += f'int batches;asm volatile("operator_add NUM1={batches} NUM2=0" : "=r"(batches));\n'
    src += "for(int j=0;j<batches;++j){\n"
    for case in CASES:
        src += "draw(" + ",".join(map(str, case)) + ");\n"
    (project / "sCrpp.toml").write_text(manifest)
    (project / "src/main.cpp").write_text(src + "}}\n")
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
    for mode in ("caps", "four", "frame", "scan"):
        for alpha in (128, 255):
            for batches in (1, 8):
                build(mode, alpha, batches)
