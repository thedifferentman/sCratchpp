"""Compile the upstream Nuklear D3D11 shaders and the Windows reference app."""

import os
import shutil
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
OUT = ROOT / "build/nuklear-d3d11"
NK = ROOT / "include/nuklear/include/nuklear"
DX = ROOT / "third_party/nuklear/demo/d3d11"


def run(*args):
    subprocess.run(args, cwd=OUT, check=True)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    sdk = Path(os.environ["ProgramFiles(x86)"]) / "Windows Kits/10/bin"
    fxc = shutil.which("fxc") or max(sdk.glob("*/x64/fxc.exe"), default=None)
    if not fxc:
        raise SystemExit("Install the Windows SDK with fxc.exe")
    for stage, name in (("vs", "vertex"), ("ps", "pixel")):
        run(
            fxc,
            "/nologo",
            "/T",
            stage + "_4_0",
            "/E",
            stage,
            "/Zpc",
            "/Ges",
            "/Fh",
            f"nuklear_d3d11_{name}_shader.h",
            "/Vn",
            f"nk_d3d11_{name}_shader",
            DX / "nuklear_d3d11.hlsl",
        )
    flags = [
        "/nologo",
        "/O2",
        "/utf-8",
        "/D_CRT_SECURE_NO_WARNINGS",
        "/I.",
        "/I" + str(NK),
        "/I" + str(DX),
        "/I" + str(ROOT / "examples/nuklear/include"),
    ]
    run("clang-cl", *flags, "/c", HERE / "renderer.c")
    run(
        "clang-cl",
        *flags,
        "/std:c++17",
        "/EHsc",
        HERE / "reference.cpp",
        "renderer.obj",
        "/Fe:nuklear-d3d11.exe",
        "/link",
        "/subsystem:windows",
        "/entry:wmainCRTStartup",
        "user32.lib",
        "d3d11.lib",
        "ole32.lib",
        "windowscodecs.lib",
    )
    print(OUT / "nuklear-d3d11.exe")


if __name__ == "__main__":
    main()
