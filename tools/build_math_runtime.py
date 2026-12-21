"""Build a private, lazily linked libm for ordinary LLVM math intrinsics."""
from concurrent.futures import ThreadPoolExecutor
import hashlib
import os
from pathlib import Path
import re
import subprocess

from toolchain import resolve_executable

ROOT = Path(__file__).resolve().parents[1]
MUSL = ROOT / "third_party/musl"
SHIM = ROOT / "runtime/math"


def build(clang: str, output: Path, target: str) -> None:
    for line in (MUSL / "SOURCE_SHA256SUMS").read_text().splitlines():
        digest, name = line.split("  ", 1)
        if hashlib.sha256((MUSL / name).read_bytes()).hexdigest() != digest:
            raise RuntimeError(f"musl source verification failed for {name}")
    sibling = Path(clang).with_name("llvm-link" + Path(clang).suffix)
    link = os.environ.get("SCRATCH_LLVM_LINK") or (str(sibling) if sibling.is_file() else "llvm-link-22")
    linker = resolve_executable(link, "LLVM bitcode linker")
    objects = output / "math"
    objects.mkdir(exist_ok=True, parents=True)
    flags = [clang, "--target=" + target, "-ffreestanding", "-fno-builtin", "-fno-math-errno",
             "-ffp-contract=off", "-mlong-double-64", "-O1", "-fno-vectorize", "-fno-slp-vectorize",
             "-fno-unroll-loops", "-I", str(SHIM), "-include", "features.h", "-emit-llvm"]

    def compile_source(source):
        dest = objects / (source.stem + ".bc")
        subprocess.run([*flags, "-c", str(source), "-o", str(dest)], check=True)
        return str(dest)

    sources = sorted((MUSL / "math").glob("*.c")) + [SHIM / "powi.c"]
    with ThreadPoolExecutor(max_workers=6) as pool:
        ir = subprocess.check_output([linker, "-S", *pool.map(compile_source, sources)], text=True)
    unresolved = re.findall(r"^declare [^@]*@((?!llvm\.)[^(]+)", ir, re.MULTILINE)
    if unresolved:
        raise RuntimeError(f"Unresolved math dependencies: {unresolved}")
    # Reserve functions and data alike. Never bind to a user's libc symbols.
    ir = re.sub(r"@(?!llvm\.)([\w.]+)", r"@__sclr_math_\1", ir)
    ll = output / "scratch-math.ll"
    ll.write_text(ir, encoding="utf-8")
    subprocess.run([clang, "--target=" + target, "-emit-llvm", "-c", str(ll), "-o", str(output / "scratch-math.bc")], check=True)
    # Keep the individual Sun and Arm notices with the aggregate musl license.
    notices = {}
    for source in sorted((MUSL / "math").iterdir()):
        for comment in re.findall(r"/\*.*?\*/", source.read_text(encoding="utf-8"), re.DOTALL):
            if "Copyright" in comment:
                notices.setdefault(comment, []).append(source.name)
    license_text = (MUSL / "COPYRIGHT").read_text(encoding="utf-8")
    for notice, files in notices.items():
        license_text += "\n" + ", ".join(files) + "\n" + notice + "\n"
    (output / "musl-COPYRIGHT.txt").write_bytes(license_text.encode("utf-8"))
