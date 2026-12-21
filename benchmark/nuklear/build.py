"""Build the same Nuklear panel with and without the idle redraw check."""

import json
import shutil
import subprocess
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEMO = ROOT / "examples/nuklear"
BASE = ROOT / "build/nuklear-continuous"


def build(project):
    subprocess.run(["scrate", "build", "--locked"], cwd=project, check=True)
    sb = project / "build/project.sb3"
    with zipfile.ZipFile(sb) as archive:
        targets = json.loads(archive.read("project.json"))["targets"]
    print(project.name, sum(len(t["blocks"]) for t in targets), sb.stat().st_size)


if __name__ == "__main__":
    build(DEMO)
    for directory in ("include", "src"):
        (BASE / directory).mkdir(parents=True, exist_ok=True)
    for file in (
        "sCrpp.toml",
        "scrate.lock",
        "include/panel.hpp",
    ):
        shutil.copyfile(DEMO / file, BASE / file)
    src = (DEMO / "src/main.cpp").read_text(encoding="utf-8")
    guard = "if (!(p == previous))"
    if src.count(guard) != 1:
        raise ValueError("Expected one redraw condition")
    (BASE / "src/main.cpp").write_text(
        src.replace(guard, "if (true)"), encoding="utf-8"
    )
    build(BASE)
