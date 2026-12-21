"""Compare atlas bounds, alpha centroids and actual TurboWarp pen positions."""

import json
import os
import shutil
import subprocess
import zipfile
from base64 import b64encode
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build/nuklear-glyphs"
DEMO = ROOT / "examples/nuklear"
GLYPHS = "字中日国上心山小口。"
SOURCE = """#include <shapes/shapes.hpp>
using namespace scratch::shapes;
int main() {
    init(480);
    const int sizes[] = {9,12,16,18,24,32};
    const char *glyphs[] = {LABELS};
    for (int row=0; row<6; ++row)
        for (int col=0; col<10; ++col)
            text(-216 + col*48 - sizes[row]/2, 150-row*60, sizes[row], glyphs[col], 0);
}
"""


def main():
    (OUT / "src").mkdir(exist_ok=True, parents=True)
    for file in ("sCrpp.toml", "scrate.lock"):
        shutil.copyfile(DEMO / file, OUT / file)
    (OUT / "src/main.cpp").write_text(
        SOURCE.replace("LABELS", ", ".join(f'"{g}"' for g in GLYPHS)), encoding="utf-8"
    )
    subprocess.run(["scrate", "build", "--locked"], cwd=OUT, check=True)
    sb = OUT / "build/project.sb3"
    with zipfile.ZipFile(sb) as archive:
        targets = json.loads(archive.read("project.json"))["targets"]
    print("blocks", sum(len(t["blocks"]) for t in targets))
    subprocess.run(
        ["node", "benchmark/shapes/run.cjs", str(sb.relative_to(ROOT))],
        cwd=ROOT,
        env={**os.environ, "SCALE": "1"},
        check=True,
    )
    pen = np.asarray(Image.open(sb.with_name("project-1.png")).getchannel("A"))
    assets = OUT / "build/generated/shapes/resources"
    slots = np.loadtxt(assets / "glyph.txt", dtype=int)
    han = slots[0x4E00:0xA000]
    han = han[han != 0]
    print("Han glyphs", len(han))
    sizes = np.loadtxt(assets / "sizes.txt", dtype=int)
    pitches = np.loadtxt(assets / "pitches.txt", dtype=int)
    measurements = {}
    for row, (em, k) in enumerate(zip(sizes, pitches, strict=True)):
        (page,) = assets.glob(f"atlas-*-k{k}-{em}-0.png")
        alpha = np.asarray(Image.open(page).convert("RGBA").getchannel("A"))
        n = len(alpha) // int(k)
        masks = alpha.reshape(n, k, n, k).transpose(1, 3, 0, 2).reshape(k * k, n, n)
        ink = masks.max(axis=2) >= 64
        top, bottom = ink.argmax(axis=1), ink[:, ::-1].argmax(axis=1)
        bounds = (top - bottom) / 2
        mass = masks.sum(axis=2)
        centroid = (mass @ (np.arange(n) + 0.5 - n / 2)) / np.maximum(
            mass.sum(axis=1), 1
        )
        measurements[int(em)] = {}
        for col, char in enumerate(GLYPHS):
            x, y = 24 + col * 48 + em % 2, 30 + row * 60
            patch = pen[y - n // 2 : y + n // 2, x - n // 2 : x + n // 2]
            if not np.array_equal(patch, masks[slots[ord(char)]]):
                raise ValueError(f"Glyph mismatch at {em} px: {char}")
            slot = slots[ord(char)]
            measurements[int(em)][char] = [
                int(x),
                y,
                n,
                int(top[slot]),
                int(bottom[slot]),
                float(centroid[slot]),
            ]
        i = slots[ord("字")]
        print(
            f"{em}px: 字 top={top[i]} bottom={bottom[i]} center={bounds[i]:+.2f} ink={centroid[i]:+.2f}; "
            f"Han mean center={bounds[han].mean():+.2f} ink={centroid[han].mean():+.2f}"
        )
    source = b64encode(sb.with_name("project-1.png").read_bytes()).decode("ascii")
    template = Path(__file__).with_name("glyphs.html").read_text(encoding="utf-8")
    (OUT / "glyphs.html").write_text(
        template.replace("/*DATA*/", json.dumps(measurements)).replace(
            "PEN_PNG", source
        ),
        encoding="utf-8",
    )


if __name__ == "__main__":
    main()
