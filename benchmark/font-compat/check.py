"""Check independent atlas readback and the end-to-end sample."""

import json
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2] / "build/font-compat"


def read(name):
    return json.loads((ROOT / (name + ".json")).read_text())


def frame(name):
    with Image.open(ROOT / (name + ".png")) as img:
        return np.asarray(img).astype(int)


for mode, players, total in [
    ("sweep", ["tw", "scratch"], 45246),
    ("bmp", ["tw", "scratch"], 331686),
    ("safe", ["sw-scratch"], 45246),
]:
    for player in players:
        report = read(mode + "/" + player)["stats"]
        assert sum(row["total"] for row in report) == total
        assert all(row["wrong"] == 0 and row["pixels"] == 0 for row in report)
        print(mode, player, total, "identical masks")

ref = frame("direct/hq")
assert np.count_nonzero(ref != frame("direct/tw")) > 10000
assert np.count_nonzero(ref != frame("direct/scratch")) > 10000
for name in [
    "lever/tw",
    "lever/scratch",
    "compat/tw",
    "auto/tw",
    "auto/scratch",
    "auto/tw-2",
]:
    assert read(name)["zoom"] == 1
    assert np.array_equal(ref, frame(name)), name
for q in ("1.5", "2"):
    assert read("auto/hq-" + q)["zoom"] == float(q)
    assert np.array_equal(frame("auto/hq-" + q), frame("autodirect/hq-" + q))
for player in ("tw", "scratch"):
    assert np.max(abs(ref - frame("autosafe/sw-" + player))) <= 3

comparison = read("compare")
for name in ("lever", "compat"):
    assert read(name + "/tw")["count"] == read("direct/hq")["count"]
    assert (
        len(comparison[name]["samples"]) == len(comparison["direct"]["samples"]) == 93
    )
    ratio = comparison[name]["median"] / comparison["direct"]["median"]
    print(name, "TurboWarp median ratio", ratio)
    assert ratio <= 1.5
