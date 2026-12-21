"""Build sparse SVG glyph atlases and self-contained sCr++ stamp tests."""

import json
import os
import subprocess
import zipfile
from pathlib import Path

from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.ttLib import TTFont

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build/glyph-atlas"
FONT = Path(os.environ.get("STUDY_FONT", "C:/Windows/Fonts/msyh.ttc"))
# name, columns, rows, design em, total glyphs
SETUPS = [
    ("wall-narrow20", 1, 20, 24, 960),
    ("wall-narrow8", 1, 8, 48, 960),
    ("narrow-mixed", 1, 8, 48, 960),
    ("narrow-compact", 1, 20, 24, 960),
    ("wall-single", 1, 1, 24, 960),
    ("wall-col16", 1, 16, 24, 960),
    ("wall-col8", 1, 8, 48, 960),
    ("wall-slim6", 1, 6, 96, 960),
    ("wall-col20", 1, 20, 24, 960),
    ("mixed", 1, 8, 48, 960),
    ("slim6", 1, 6, 96, 96),
    ("slim4", 1, 4, 96, 96),
    ("slim8", 1, 8, 64, 96),
    ("slim6big", 1, 6, 96, 960),
    ("slim4big", 1, 4, 96, 960),
    ("slim8big", 1, 8, 64, 960),
    ("grid24", 6, 4, 48, 96),
    ("single", 1, 1, 24, 96),
    ("row8", 8, 1, 24, 96),
    ("col8", 1, 8, 24, 96),
    ("col16", 1, 16, 24, 96),
    ("col32", 1, 32, 12, 96),
    ("col8hq", 1, 8, 48, 96),
    ("row96", 96, 1, 3, 96),
    ("col96", 1, 96, 4, 96),
    ("grid4", 4, 4, 12, 96),
    ("grid96", 12, 8, 12, 96),
    ("grid4hq", 4, 4, 24, 96),
    ("col4hq", 1, 4, 48, 96),
    ("single960", 1, 1, 24, 960),
    ("col16big", 1, 16, 24, 960),
    ("col8big", 1, 8, 48, 960),
]
# For an em of 12 the center separations are 504 and 384.
SX, SY = 42, 32
TEXT = [
    "文字渲染实验中文字体与数字0123456789AaBbCc!?",
    "图形界面设置文件编辑选择输入输出显示颜色大小",
    "窗口标题保存取消重新加载",
    "运行调试停止返回",
    "矢量图章测试",
]


def content(glyphs):
    labels = []
    for text, em, y in zip(
        TEXT, [12, 16, 24, 32, 48], [136, 84, 20, -50, -132], strict=True
    ):
        for j, ch in enumerate(text):
            labels.append(
                (glyphs.index(ch), round((j - (len(text) - 1) / 2) * em * 1.07), y, em)
            )
    for ix, x, y in [(0, -233, 173), (95, 233, 173), (7, -233, -173), (88, 233, -173)]:
        labels.append((ix, x, y, 12))
    return labels


def paths():
    font = TTFont(FONT, fontNumber=0)
    cmap = font.getBestCmap()
    chars = list(
        dict.fromkeys(
            "".join(TEXT)
            + "一二三四五六七八九十语言程序测试精度超大图片尺寸字体渲染中文字符显示效果简体小型面板按钮菜单开关"
        )
    )
    for cp in range(0x4E00, 0x9FFF):
        if len(chars) >= 960:
            break
        if cp in cmap and chr(cp) not in chars:
            chars.append(chr(cp))
    glyphs = font.getGlyphSet()
    data = []
    for ch in chars[:960]:
        g = glyphs[cmap[ord(ch)]]
        pen = SVGPathPen(glyphs)
        g.draw(pen)
        data.append((pen.getCommands(), g.width))
    return chars, data, font["head"].unitsPerEm


def build(config, chars, data, upem):
    name, cols, rows, em, total = config
    project = OUT / name
    assets = project / "resources"
    assets.mkdir(parents=True, exist_ok=True)
    (project / "src").mkdir(exist_ok=True)
    pitch = cols * rows
    assert total % pitch == 0
    pad = em * 5 // 8 if "slim" in name or "narrow" in name else em
    w, h = 2 * pad + em * SX * (cols - 1), em * (2 + SY * (rows - 1))
    manifest = """version=1
[package]
name="atlas"
version="0.1.0"
[turbowarp]
high_quality_pen=true
remove_limits=true
offscreen_sprites=true
[[lists]]
file="text.txt"
readonly=true
"""
    for page in range(total // pitch):
        svg = [
            f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}"><g fill="#1c3658">'
        ]
        for j in range(pitch):
            path, advance = data[page * pitch + j]
            x = pad + em * (SX * (j % cols) - advance / (2 * upem))
            y = em * (1 + SY * (j // cols) + 0.38)
            svg.append(
                f'<path transform="translate({x} {y}) scale({em / upem} {-em / upem})" d="{path}"/>'
            )
        svg.append("</g></svg>")
        (assets / f"p{page}.svg").write_text("".join(svg), encoding="utf-8")
        manifest += f'[[costumes]]\nfile="p{page}.svg"\ncenter=[{pad},{em}]\n'
    labels = content(chars)
    if name.startswith("wall-"):
        # 32 columns x 30 rows. A prime stride changes pages on every draw.
        labels = [
            ((i * 137) % total, (i % 32) * 15 - 232, 174 - (i // 32) * 12, 12)
            for i in range(960)
        ]
    if name in ("mixed", "narrow-mixed", "narrow-compact"):
        # Separate only the larger text. Extra pages keep the same slot index math.
        shift = total
        selected = sorted({i for i, x, y, size in labels if size > em / 2})
        labels = [
            (shift + pitch * selected.index(i) if size > em / 2 else i, x, y, size)
            for i, x, y, size in labels
        ]
        for i in selected:
            path, advance = data[i]
            svg = (
                f'<svg xmlns="http://www.w3.org/2000/svg" width="{2 * em}" height="{2 * em}" viewBox="0 0 {2 * em} {2 * em}">'
                f'<path fill="#1c3658" transform="translate({em * (1 - advance / (2 * upem))} {em * 1.38}) scale({em / upem} {-em / upem})" d="{path}"/></svg>'
            )
            (assets / f"b{i}.svg").write_text(svg)
            manifest += f'[[costumes]]\nfile="b{i}.svg"\ncenter=[{em},{em}]\n'

    (assets / "text.txt").write_text(
        "".join(f"{v}\n" for label in labels for v in label)
    )
    (project / "sCrpp.toml").write_text(manifest)
    code = """#include <scratch.hpp>

int main() {
    scratch::pen_up();
    scratch::clear();
    asm volatile(R"asm(
      data_setvariableto VARIABLE="pos" VALUE=0;
      data_setvariableto VARIABLE="page" VALUE=-1;
      control_repeat TIMES=(operator_divide NUM1=(data_lengthoflist LIST="atlas::text") NUM2=4) SUBSTACK=%{
"""
    for var in ("id", "x", "y", "em"):
        code += f'''        data_changevariableby VARIABLE="pos" VALUE=1;
        data_setvariableto VARIABLE="{var}" VALUE=(operator_add NUM1=0 NUM2=(data_itemoflist LIST="atlas::text" INDEX=(data_variable VARIABLE="pos")));
'''
    code += """        data_setvariableto VARIABLE="next" VALUE=(operator_mathop OPERATOR="floor" NUM=(operator_divide NUM1=(data_variable VARIABLE="id") NUM2=@PITCH@));
        control_if CONDITION=(operator_not OPERAND=(operator_equals OPERAND1=(data_variable VARIABLE="page") OPERAND2=(data_variable VARIABLE="next"))) SUBSTACK=%{
          data_setvariableto VARIABLE="page" VALUE=(data_variable VARIABLE="next");
          looks_switchcostumeto COSTUME=(operator_add NUM1=2 NUM2=(data_variable VARIABLE="page"));
        %};
        data_setvariableto VARIABLE="slot" VALUE=(operator_mod NUM1=(data_variable VARIABLE="id") NUM2=@PITCH@);
        looks_setsizeto SIZE=(operator_divide NUM1=(operator_multiply NUM1=100 NUM2=(data_variable VARIABLE="em")) NUM2=@EM@);
        motion_gotoxy X=(operator_subtract NUM1=(data_variable VARIABLE="x") NUM2=(operator_multiply NUM1=(operator_mod NUM1=(data_variable VARIABLE="slot") NUM2=@COLS@) NUM2=(operator_multiply NUM1=@SX@ NUM2=(data_variable VARIABLE="em"))))
                      Y=(operator_add NUM1=(data_variable VARIABLE="y") NUM2=(operator_multiply NUM1=(operator_mathop OPERATOR="floor" NUM=(operator_divide NUM1=(data_variable VARIABLE="slot") NUM2=@COLS@)) NUM2=(operator_multiply NUM1=@SY@ NUM2=(data_variable VARIABLE="em"))));
        pen_stamp;
      %};
    )asm" ::: "memory");
}
"""
    for key, v in [
        ("PITCH", pitch),
        ("EM", em),
        ("COLS", cols),
        ("SX", SX),
        ("SY", SY),
    ]:
        code = code.replace("@" + key + "@", str(v))
    (project / "src/main.cpp").write_text(code)
    subprocess.run(["scrate", "build"], cwd=project, check=True)
    sb = project / "build/project.sb3"
    with zipfile.ZipFile(sb) as z:
        blocks = sum(
            len(t["blocks"]) for t in json.loads(z.read("project.json"))["targets"]
        )
    meta = {
        "cols": cols,
        "rows": rows,
        "em": em,
        "total": total,
        "pages": manifest.count("[[costumes]]"),
        "w": w,
        "h": h,
        "labels": labels,
        "blocks": blocks,
        "size": sb.stat().st_size,
    }
    (project / "meta.json").write_text(json.dumps(meta))
    print(name, meta["pages"], w, h, blocks, meta["size"], len(labels), flush=True)


if __name__ == "__main__":
    import sys

    source = paths()
    for config in SETUPS:
        if not sys.argv[1:] or config[0] in sys.argv[1:]:
            build(config, *source)
