"""Compile real SB3s and check the numeric mode matrix on both VMs."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import itertools
import json
from pathlib import Path
import subprocess
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
MODES = ("strict", "fast", "ultra")
HEADER = 'target datalayout = "e-p:64:64-i64:64-n8:16:32:64-S128"\n'


def memory():
    lines = [HEADER, "@buf = global [64 x i8] zeroinitializer",
             "declare void @llvm.memmove.p0.p0.i64(ptr, ptr, i64, i1 immarg)",
             "declare void @llvm.memset.p0.i64(ptr, i8, i64, i1 immarg)",
             "define i32 @main() {", "entry:"]
    model = bytearray(64)
    for i in range(64):
        lines.append(f"%p{i} = getelementptr i8, ptr @buf, i32 {i}")
    checks = []

    def write(offset, n, value, typed=None):
        model[offset:offset+n] = value.to_bytes(n, "little")
        lines.append(f"store volatile {typed or f'i{n*8} {value}'}, ptr %p{offset}, align 1")

    def expect(offset, n):
        value = int.from_bytes(model[offset:offset+n], "little")
        i = len(checks)
        lines.extend([f"%x{i} = load volatile i{n*8}, ptr %p{offset}, align 1",
                      f"%ok{i} = icmp eq i{n*8} %x{i}, {value}",
                      f"%r{i} = select i1 %ok{i}, i32 {checks[-1] if checks else 0}, i32 {i+1}"])
        checks.append(f"%r{i}")

    def move(d, s, n):
        model[d:d+n] = model[s:s+n]
        lines.append(f"call void @llvm.memmove.p0.p0.i64(ptr %p{d}, ptr %p{s}, i64 {n}, i1 false)")

    for n in [2, 4, 8, 16]:
        pattern = int.from_bytes(bytes(range(1, n+1)), "little")
        for j in range(n):
            write(3, n, pattern)
            expect(3+j, 1)
            write(3, n, pattern)
            write(3+j, 1, 255-j)
            expect(3, n)
    for n, value, typed in [(2, 0xc100, "half 0xHC100"), (2, 0x4000, "bfloat 0xR4000"),
                            (4, 0x3fc00000, "float 1.5"), (8, 0xc002000000000000, "double -2.25")]:
        write(5, n, value, typed)
        move(30, 5, n)
        expect(30, n)
        expect(5, n)
    write(1, 8, 0x123456789abcdef0)
    write(9, 4, 0x10002)
    write(13, 2, 0xcafe)
    move(2, 1, 14)
    move(1, 2, 13)
    expect(0, 16)
    write(5, 8, 0xc002000000000000, "double -2.25")
    lines.append("call void @llvm.memset.p0.i64(ptr %p7, i8 99, i64 3, i1 false)")
    model[7:10] = b"ccc"
    expect(5, 8)
    write(1, 4, 0x04030201)
    lines.append("%old = atomicrmw add ptr %p1, i32 42 seq_cst, align 1")
    model[1] += 42
    expect(1, 4)
    lines += ["ret i32 " + checks[-1], "}"]
    return "\n".join(lines) + "\n"


ARITHMETIC = HEADER + """
define float @twice(float %a) {
  %r = fmul float %a, 2.0
  ret float %r
}
define i32 @main() {
  %a = add i64 4294967295, 1
  %b = lshr i64 %a, 32
  %c = trunc i64 %b to i32
  %q = sdiv i32 -13, 5
  %r = srem i32 -13, 5
  %s = add i32 %q, %r
  %x = sitofp i32 %s to float
  %y = call float @twice(float %x)
  %z = fptosi float %y to i32
  %sum = add i32 %z, %c
  %ans = add i32 %sum, 51
  ret i32 %ans
}
"""
QUAD = HEADER + """
@value = global fp128 0xL00000000000000000000000000000000
define i32 @main() {
  %a = fpext double 1.0 to fp128
  %b = fpext double 0x3B90000000000000 to fp128
  %c = fadd fp128 %a, %b
  %d = fmul fp128 %c, %c
  %e = fdiv fp128 %d, %c
  store volatile fp128 %e, ptr @value
  %bits = load volatile i128, ptr @value
  %f = bitcast i128 %bits to fp128
  %diff = fsub fp128 %f, %a
  %ok = fcmp oeq fp128 %diff, %b
  %ulp = fpext double 0x3FF0000000000001 to fp128
  %raw = bitcast fp128 %ulp to i128
  %field = lshr i128 %raw, 56
  %middle = trunc i128 %field to i8
  %right = icmp eq i8 %middle, 16
  %result = zext i1 %ok to i32
  %checked = select i1 %right, i32 %result, i32 2
  ret i32 %checked
}
"""
WIDE = HEADER + """
@a = global i64 9007199254740992
@b = global i32 -1
define i32 @main() {
  %n = load volatile i64, ptr @a
  %sum = add i64 %n, 1
  %diff = sub i64 %sum, %n
  %m = mul i64 %diff, 7
  %q = sdiv i64 %m, 2
  %narrow = trunc i64 %q to i32
  %x = load volatile i32, ptr @b
  %mul = mul i32 %x, %x
  %answer = add i32 %mul, %narrow
  ret i32 %answer
}
"""
PRECISION = HEADER + """
define i32 @main() {
  %x = fadd float 16777216.0, 1.0
  %y = fsub float %x, 16777216.0
  %z = fptosi float %y to i32
  ret i32 %z
}
"""


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("compiler", type=Path)
    parser.add_argument("--node", default="node", help="Node.js executable for both VM runners")
    parser.add_argument("--vm", choices=["scratch", "turbowarp", "both"], default="both")
    parser.add_argument("--fixtures", action="store_true", help="also exercise every positive LLVM fixture")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    engines = ["scratch", "turbowarp"] if args.vm == "both" else [args.vm]
    with tempfile.TemporaryDirectory() as tmp:
        def check(case):
            name, source, integer, fp, expected, *extra = case
            basename = Path(tmp) / f"{name}-{integer}-{fp}"
            if isinstance(source, Path):
                ll = source
            else:
                ll = basename.with_suffix(".ll")
                ll.write_text(source, encoding="utf-8")
            out = basename.with_suffix(".sb3")
            subprocess.run([compiler, ll, "--integer-mode", integer, "--float-mode", fp, "-o", out, *extra],
                           check=True, stdout=subprocess.DEVNULL)
            with zipfile.ZipFile(out) as archive:
                blocks = sum(len(t["blocks"]) for t in json.loads(archive.read("project.json"))["targets"])
            for engine in engines:
                result = subprocess.run([args.node, ROOT / "tests/vm_runner.cjs", out, "--vm", engine, "--list-limit", "1"],
                                        capture_output=True, check=True, timeout=60)
                data = json.loads(result.stdout)
                v = data["variables"]
                assert data["status"] == "completed" and v.get("__scl_status") == "done" and int(v["exit_code"]) == expected, (
                    basename.name, engine, v.get("__scl_status"), v.get("exit_code"), expected, data.get("error"))
            print(basename.name, blocks, "blocks", flush=True)

        cases = [(name, source, a, b, result) for a,b in itertools.product(MODES, repeat=2)
                 for name,source,result in [("memory", memory(), 0), ("arithmetic", ARITHMETIC, 42)]]
        cases += [("quad", QUAD, "fast", b, int(b == "fast")) for b in MODES[1:]]
        cases += [("precision", PRECISION, "fast", b, int(b == "ultra")) for b in MODES]
        cases += [("wide", WIDE, a, "strict", 0 if a == "ultra" else 4) for a in MODES]
        if args.fixtures:
            root = ROOT / "tests" / "fixtures"
            fixtures = json.loads((root / "manifest.json").read_bytes())["fixtures"]
            for fixture in fixtures:
                if "expectedExitCode" not in fixture:
                    continue
                path = root / fixture["file"]
                for a, b in itertools.product(MODES, repeat=2):
                    cases.append(("ir-" + path.stem, path, a, b, fixture["expectedExitCode"],
                                  *fixture.get("compilerArgs", [])))
        with ThreadPoolExecutor(3) as pool:
            list(pool.map(check, cases))
        print(f"{len(cases)*len(engines)} VM checks passed")


if __name__ == "__main__":
    main()
