import json
import shutil
import subprocess
import zipfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path


def build(mode):
    p = Path("build/nk-clip") / ("probe-" + mode)
    (p / "src").mkdir(parents=True, exist_ok=True)
    (p / "resources").mkdir(exist_ok=True)
    (p / "resources/square.svg").write_text(
        '<svg xmlns="http://www.w3.org/2000/svg" width="20" height="20"><rect width="20" height="20" fill="red"/></svg>'
    )
    shutil.copyfile("benchmark/shapes/clipping.cpp", p / "src/main.cpp")
    (p / "resources/atlas.svg").write_text(
        '<svg xmlns="http://www.w3.org/2000/svg" width="60" height="60">'
        '<rect width="60" height="60" fill="red"/>'
        '<rect x="20" y="20" width="20" height="20" fill="lime"/>'
        '<rect x="40" width="20" height="20" fill="blue"/></svg>'
    )
    (p / "sCrpp.toml").write_text(f'''version=1
[package]
name="clip_test"
[dependencies]
nuklear={{path="../../../include/nuklear"}}
[shapes]
clipping="{mode}"
[shapes.font]
preset="standard"
charset="gb2312"
[[shapes.images]]
file="square.svg"
[[shapes.images]]
file="atlas.svg"
[turbowarp]
offscreen_sprites=true
remove_limits=true
[build]
integer_mode="fast"
float_mode="fast"
''')
    subprocess.run(["scrate", "build", "--offline", "--incremental"], cwd=p, check=True)
    sb = p / "build/project.sb3"
    with zipfile.ZipFile(sb) as archive:
        project = json.loads(archive.read("project.json"))
    tw = mode == "turbowarp"
    assert ("xeltallivclipblend" in project["extensions"]) == tw
    assert ("xeltallivclipblend" in project.get("extensionURLs", {})) == tw
    print(mode, sum(len(t["blocks"]) for t in project["targets"]), "blocks")


with ThreadPoolExecutor(2) as pool:
    list(pool.map(build, ["discard", "turbowarp"]))
