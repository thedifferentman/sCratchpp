"""Build Shapes workloads matching the triangle-stamp gallery. Run at repo root."""

import json
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build/shapes"
sys.path.insert(0, str(ROOT / "benchmark/triangle-stamp"))
from seam import CASES, SCENES


def build(name, body, extra="", *, restricted=False):
    path = OUT / name
    (path / "src").mkdir(parents=True, exist_ok=True)
    limits = "false" if restricted else "true"
    (path / "sCrpp.toml").write_text(
        f"""version=1
[package]
name="shapesbench"
[dependencies]
shapes={{path="../../../include/shapes",version="0.1.1"}}
[turbowarp]
high_quality_pen=true
offscreen_sprites={limits}
remove_limits={limits}
"""
        + extra,
        encoding="utf-8",
    )
    (path / "src/main.cpp").write_text(
        """#include <shapes/shapes.hpp>
using namespace scratch::shapes;
int main(){
"""
        + ("    init();\n" if restricted else "    init(960);\n")
        + body
        + "\n}\n",
        encoding="utf-8",
    )
    subprocess.run(["scrate", "build"], cwd=path, check=True)
    sb = path / "build/project.sb3"
    data = json.loads(zipfile.ZipFile(sb).read("project.json"))
    print(
        name,
        sum(len(t["blocks"]) for t in data["targets"]),
        sb.stat().st_size,
        flush=True,
    )


if __name__ == "__main__":
    if sys.argv[1:] == ["fence"]:
        build(
            "fence",
            """
    line(-940, 37, 940, 197, 3, 0x2455cc);
    bezier({-530, 180}, {-200, 20}, {140, 155}, {430, 5}, 4, 0x086455);
    round_rect(-305, -70, 94, 115, 17, 0x434066);
    circle(274, 8, 54, 0x8a3ad1);
    triangle(-640, -138, -80, -35, -90, -125, 0x193358);
    triangle(540, -106, 83, -95, 146, -19, {0xe76c3a, 190});
    round_rect(-37, -144, 74, 3, 1, {0xff4040, 173});
    rect(-32, -155, 63, 1, {0x1190aa, 150});
    ellipse(-90, 45, 2, 1, 0x0051ff);
    ellipse(0, 730, 144, 640, {0xda344b, 130}, 0);
    image(0, -137, 8, 110, 56, 255, 21);
    image(0, 123, 8, 69, 94, 195, -25);
    image(0, 0, -1, 2, 2);
    image(0, 0, -74, 106, 106);
    text(-263, 175, 16, "边缘文字 Shapes", 0x115580);
    text(172, -176, 16, "Shape 字形", 0x115580);
    text(-240, 149, 2, "AB 中文 0123456789", 0x445166);
""",
            """
[[shapes.images]]
file="../../../template/resources/marker.svg"
[shapes.font]
charset="gb2312"
""",
            restricted=True,
        )
        sys.exit()
    for name, color in [
        ("opaque", "0x2355ee"),
        ("alpha", "{0x2355ee,128}"),
        ("axis", "{0x0055ee,128}"),
    ]:
        lines = [
            'int batches;asm volatile("operator_add NUM1=16 NUM2=0":"=r"(batches));',
            "for(int j=0;j<batches;++j){",
        ]
        for case in CASES:
            lines.append("triangle(" + ",".join(map(str, case)) + "," + color + ");")
        build(name, "\n".join(lines) + "\n}")

    build(
        "img",
        """
    image(0,-165,85,108,108);
    image(0,0,85,140,70);
    image(0,163,85,68,108);
    image(0,-154,-83,96,96,120,30);
    image(0,0,-83,150,98,200,20);
    image(1,167,-83,78,78);
""",
        """
[[costumes]]
file="../../../template/resources/marker.svg"
[[shapes.images]]
file="../../../template/resources/marker.svg"
[[shapes.images]]
file="../../../include/shapes/resources/dot.png"
""",
    )
    build(
        "coverage",
        """
    round_rect(-214,100,98,40,100,{0x2355ee,128});
    rect(-50,100,99,40,{0x999999,128});
    ellipse(152,120,55,22,{0x00ff88,192});
    triangle(-210,-32,-210,54,-116,54,{0xe14b68,128});
    triangle(-210,-32,-116,-32,-116,54,{0xe14b68,128});
    line(-48,12,48,12,16,{0x15905c,128});
    circle(150,12,28,{0x724adb,128});
    Point p[]={{-205,-76},{-125,-144},{-205,-144},{-125,-76},{-205,-76}};
    polygon(p,5,{0x3682e8,128});
    Point q[]={{-45,-144},{45,-144},{45,-144},{45,-78},{0,-108},{-45,-78}};
    polygon(q,6,0xf0931d);
    rect(110,-144,80,66,0x5c458d,true);
    triangle(0,0,0,0,0,0,0);
    circle(0,0,100,{0xff0000,0});
    line(0,0,0,0,20,0x00ff00,true);
    round_rect(0,0,-20,10,1,0);
    bezier({-48,-50},{-10,-30},{0,-60},{48,-50},3,0x0099ff,false);
""",
    )
    # Same paired edges as the standalone seam study.
    pairs = SCENES[1]
    for name, scene in (("paired", pairs), ("single", CASES)):
        build(
            name,
            "\n".join(
                "triangle(" + ",".join(map(str, case)) + ",{0x2355ee,128});"
                for case in scene
            ),
        )
