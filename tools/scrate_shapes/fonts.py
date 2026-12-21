"""Paged, interleaved nearest-neighbor glyph masks. No host text at runtime."""

import hashlib
import math
import os
import unicodedata
from itertools import pairwise
from pathlib import Path

from . import validate
from .blocks import (
    args,
    branch,
    expr,
    move,
    put,
    scale_skin,
    stamp,
    switch,
    transform,
    travel,
    until,
)

PRESETS = {
    "minimal": (12, 18, 24),
    "light": (9, 12, 16, 18, 24),
    "standard": (9, 12, 16, 18, 24, 32),
    "hd": (9, 12, 16, 18, 24, 32, 36, 48),
}
PRIMARY = "SourceHanSansSC-Regular.otf"
FALLBACKS = ("GoNotoCurrent-Regular.ttf", "GoNotoAncient.ttf")
# In physical pen pixels. A large offset converts a subpixel translation
# into a small scale/angle adjustment even when sprite positions are rounded.
PIVOT_DISTANCE = 8192
PITCH_LIMITS = {"normal": 120, "compat": 15}


def font_dir():
    return Path(
        os.environ.get("SCRATE_FONT_DIR", Path.home() / ".cache" / "scrate" / "fonts")
    )


def repertoire(charset):
    if charset == "utf8":
        return [i for i in range(65536) if unicodedata.category(chr(i))[0] != "C"]
    return [
        i
        for i in range(65536)
        if unicodedata.category(chr(i))[0] != "C" and chr(i).encode("gb2312", "ignore")
    ]


def atlas_center(side, k):
    # Bitmap centers in the resource manifest are expressed in source texels.
    half = side * k / 2
    return half - PIVOT_DISTANCE * k, half


def atlas(pack, files, charset, sizes, mode):
    try:
        import numpy as np
        from fontTools.ttLib import TTFont
        from PIL import Image, ImageDraw, ImageFont
    except ImportError as exc:
        raise ValueError(
            "Shapes fonts require Pillow, numpy and fonttools (pip install scrate[shapes])"
        ) from exc

    lookup = {}
    digest = hashlib.sha256(
        ("atlas-v1:" + charset + ":" + unicodedata.unidata_version).encode()
    )
    for i, file in enumerate(files):
        if not file.is_file():
            raise ValueError(
                f"Missing Shapes font {file}. Set shapes.font.files or run python -m scrate_shapes.fetch_fonts"
            )
        digest.update(hashlib.sha256(file.read_bytes()).digest())
        with TTFont(file, fontNumber=0, lazy=True) as font:
            metrics = font["hmtx"].metrics
            units = font["head"].unitsPerEm
            for cp, glyph in font.getBestCmap().items():
                if cp < 65536 and glyph != ".notdef":
                    lookup.setdefault(cp, (i, metrics[glyph][0] / units))
    # Slot zero is a visible replacement, also used for malformed UTF-8.
    glyphs = [(0xFFFD, *lookup.get(0xFFFD, (0, 1.0)))]
    index = [0] * 65536
    missing = []
    for cp in repertoire(charset):
        if cp not in lookup:
            missing.append(cp)
        elif cp != 0xFFFD:
            index[cp] = len(glyphs)
            glyphs.append((cp, *lookup[cp]))
    pack.table("glyph", index)
    pack.table("advance", [round(advance, 5) for _, _, advance in glyphs])
    (pack.folder.parent / "missing.txt").write_text(
        "".join(f"U+{cp:04X}\n" for cp in missing), encoding="utf-8"
    )
    print(
        f"Shapes {charset} ({mode}): {len(glyphs)} slots, {len(missing)} missing, see {pack.folder.parent / 'missing.txt'}",
        flush=True,
    )
    first, pitches = [], []
    for p in sizes:
        first.append(pack.next)
        side = 2 * math.ceil(0.56 * p + 1)
        k = min(PITCH_LIMITS[mode], 4096 // side, math.ceil(math.sqrt(len(glyphs))))
        pitches.append(k)
        fonts = [
            ImageFont.truetype(str(f), p, layout_engine=ImageFont.Layout.BASIC)
            for f in files
        ]
        for page, start in enumerate(range(0, len(glyphs), k * k)):
            # A change of pitch rearranges every texel, even on page zero.
            name = f"atlas-{digest.hexdigest()[:24]}-k{k}-{p}-{page}.png"
            path = pack.folder / name
            if not path.exists():
                # Pixel (u,v) of slot (col,row) lives at (k*u+col,k*v+row).
                alpha = np.zeros((side * k, side * k), np.uint8)
                for slot, (cp, font_id, advance) in enumerate(
                    glyphs[start : start + k * k]
                ):
                    mask = Image.new("L", (side, side))
                    draw = ImageDraw.Draw(mask)
                    if cp == 0xFFFD and cp not in lookup:
                        draw.rectangle((2, 2, side - 3, side - 3), outline=255)
                    else:
                        draw.text(
                            (
                                side // 2 - round(p * advance / 2),
                                side // 2 + round(0.38 * p),
                            ),
                            chr(cp),
                            font=fonts[font_id],
                            anchor="ls",
                            fill=255,
                        )
                    alpha[slot // k :: k, slot % k :: k] = np.asarray(mask)
                # Indexed PNG: constant red with a full 8-bit alpha ramp.
                image = Image.fromarray(alpha)
                image.putpalette([255, 0, 0] * 256)
                temp = path.with_suffix(".tmp")
                image.save(
                    temp, format="PNG", transparency=bytes(range(256)), compress_level=3
                )
                temp.replace(path)
            pack.costume(name, center=atlas_center(side, k), bitmap=True)
    pack.table("pitches", pitches)
    pack.table("first", first)
    pack.table("sizes", sizes)
    pack.table("thresholds", [(a + b) / 2 for a, b in pairwise(sizes)])


def decode(bounded=False):
    # ptr is a 1-based address in the guest's byte list. The first byte
    # is already loaded. Invalid continuation bytes begin the next scalar.
    setup = put(cp="byte", ptr="ptr+1", need=0, minimum=0)
    setup += branch(
        "byte>127",
        branch(
            "byte<194 or byte>244",
            put(cp=65533),
            branch(
                "byte<224",
                put(cp="byte%32", need=1, minimum=128),
                branch(
                    "byte<240",
                    put(cp="byte%16", need=2, minimum=2048),
                    put(cp="byte%8", need=3, minimum=65536),
                ),
            ),
        ),
    )
    read = put(byte="memory[ptr]+0") + branch(
        "byte>127 and byte<192",
        put(cp="cp*64+byte-128", ptr="ptr+1", need="need-1"),
        put(cp=65533, need=0),
    )
    if bounded:
        read = branch("ptr<end", read, put(cp=65533, need=0))
    setup += until("need==0", read)
    return setup + branch(
        "cp<minimum or cp>65535 or (cp>55295 and cp<57344)", put(cp=65533)
    )


def position_glyph():
    # The pen samples one texel every k texels. Center the selected residue
    # class by moving the *image* fractionally relative to its distant pivot.
    # On a 1x pen, both coordinates passed to the motion block are integers.
    d = PIVOT_DISTANCE
    code = put(sx=f"{d}+(mid-slot%k)/k", sy="(floor(slot/k)%k-mid)/k")
    code += put(pct=f"200*sqrt(sx*sx+sy*sy)/({d}*k*zoom)")
    resize = transform("90-atan(sy/sx)", "pct")
    goto = move(f"(px-{d})/zoom", "py/zoom")
    # The remote pivot is safe while the cell itself stays on stage.
    # Even the smallest (14 px) cell spans >5 units below 2.75x.
    cached = branch("not active==page", switch("page")) + resize + goto
    guarded = travel() + goto + scale_skin() + resize + switch("page")
    code += branch(
        "free==1 or (zoom<2.75 and abs(px)<safeX and abs(py)<safeY)", cached, guarded
    )
    return code + put(active="page")


def select_tier(sizes):
    return (
        branch("not zoom>0", put(zoom=1))
        + put(tier=1, target="em*zoom", advance=0)
        + until(f"tier=={len(sizes)} or target<ro_thresholds[tier]", put(tier="tier+1"))
    )


def measure(options):
    # Nuklear also measures non-NUL-terminated UTF-8 slices.
    code = args("em ptr size", 1) + select_tier(
        PRESETS[options.get("preset", "standard")]
    )
    code += put(end="ptr+size", em="ro_sizes[tier]/zoom")
    step = put(byte="memory[ptr]+0") + decode(bounded=True)
    step += put(slot="ro_glyph[cp+1]+0", advance="advance+ro_advance[slot+1]*em")
    return (
        code
        + until("not ptr<end", step)
        + f"%0 = operator_round NUM={expr('advance')};"
    )


def generate(pack, root, options, clip):
    validate(options, ("preset", "charset", "files", "mode"), "shapes.font")
    mode = options.get("mode", "normal")
    if not isinstance(mode, str) or mode not in PITCH_LIMITS:
        raise ValueError('shapes.font.mode must be "normal" or "compat"')
    preset = options.get("preset", "standard")
    charset = options.get("charset", "utf8")
    if (
        not isinstance(preset, str)
        or preset not in PRESETS
        or charset not in ("utf8", "gb2312")
    ):
        raise ValueError(
            "Shapes font requires minimal/light/standard/hd and utf8/gb2312"
        )
    if "files" in options:
        files = options["files"]
        if (
            not isinstance(files, list)
            or not files
            or not all(isinstance(s, str) and s for s in files)
        ):
            raise ValueError(
                "shapes.font.files must be a non-empty array of font paths"
            )
        files = [root / f for f in files]
    else:
        files = [font_dir() / PRIMARY]
        if charset == "utf8":
            files.extend(font_dir() / f for f in FALLBACKS)
    sizes = PRESETS[preset]
    atlas(pack, files, charset, sizes, mode)
    code = args("x y em ptr draw", 1) + select_tier(sizes)
    code += put(active=0, byte="memory[ptr]+0")
    code += put(
        k="ro_pitches[tier]+0",
        base="ro_first[tier]+0",
        mid="(k-1)/2",
        py="round(y*zoom)",
        em="ro_sizes[tier]/zoom",
    )
    if not clip.tw:
        code += branch("draw==1 and clipOn>0", preflight())
    paint = put(page="base+floor(slot/(k*k))", px="round((x+advance+width/2)*zoom)")
    paint += position_glyph() + stamp()
    step = glyph_step(branch("draw==1 and not cp==32", paint))
    return code + until("byte==0", step) + f"%0 = operator_round NUM={expr('advance')};"


def glyph_step(action):
    step = decode() + put(slot="ro_glyph[cp+1]+0", width="ro_advance[slot+1]*em")
    return step + action + put(advance="advance+width", byte="memory[ptr]+0")


def preflight():
    # Check every stamp before drawing the first one. The atlas cell includes
    # transparent padding, but also bounds overhangs and combining marks.
    code = put(clipStart="ptr", radius="ceiling(0.56*ro_sizes[tier]+1)")
    code += branch(
        "clipOn==2 or py-radius<clipB*zoom or py+radius>clipT*zoom", put(draw=0)
    )
    check = put(px="round((x+advance+width/2)*zoom)")
    check += branch("px-radius<clipL*zoom or px+radius>clipR*zoom", put(draw=0))
    code += until("byte==0 or draw==0", glyph_step(branch("not cp==32", check)))
    # On rejection the remaining loop only measures the rest of the string.
    return code + branch(
        "draw==1", put(ptr="clipStart", advance=0, byte="memory[ptr]+0")
    )
