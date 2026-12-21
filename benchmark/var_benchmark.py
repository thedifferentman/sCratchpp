"""Compare one-cell native arithmetic with the existing precise double runtime."""
import argparse, json, subprocess, sys, zipfile
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from build_stdlib import compiler_flags
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--compiler', required=True); p.add_argument('--clang', required=True)
p.add_argument('--sdk', required=True); p.add_argument('--node', default='node')
p.add_argument('--output-dir', default=str(ROOT / 'build/validation/var-benchmark'))
a = p.parse_args(); out = Path(a.output_dir).resolve(); out.mkdir(parents=True, exist_ok=True)
sdk = Path(a.sdk).resolve(); report = {'iterations': 2048, 'results': []}
def run(command):
    r = subprocess.run(list(map(str, command)), cwd=ROOT, capture_output=True, text=True,
                       encoding='utf-8', errors='replace', timeout=300)
    if r.returncode: raise RuntimeError(r.stdout[-2000:] + '\n' + r.stderr[-2000:])
    return r.stdout
for kind in ['var', 'double']:
    inputs = []
    for source in [ROOT / 'benchmark/native_var.cpp', *([ROOT / 'include/var/var.cpp'] if kind == 'var' else [])]:
        bc = out / (kind + '-' + source.stem + '.bc')
        run([a.clang, *compiler_flags(a.clang, sdk), '-std=c++17', '-O2', '-I', ROOT / 'include/var/include',
             *(['-DUSE_NATIVE_VAR'] if kind == 'var' else []), '-c', '-emit-llvm', source, '-o', bc])
        inputs.append(bc)
    sb3 = out / (kind + '.sb3')
    run([a.compiler, *inputs, '--whole-program', '--passes', 'default<O2>', '-o', sb3])
    with zipfile.ZipFile(sb3) as z:
        blocks = sum(len(t['blocks']) for t in json.loads(z.read('project.json'))['targets'])
    for vm in ['scratch', 'turbowarp']:
        result = json.loads(run([a.node, ROOT / 'tests/vm_runner.cjs', sb3, '--vm', vm,
                                 '--timeout', '240000', '--list-limit', '0']).strip().splitlines()[-1])
        assert result['status'] == 'completed' and result['variables']['__scl_status'] == 'done' and result['variables']['exit_code'] == 512, result
        report['results'].append({'kind': kind, 'blocks': blocks, **result})
        print(kind, vm, 'blocks:', blocks, 'execution minus TW compilation:', result['executionMinusThreadCompilationMs'], flush=True)
        (out / 'report.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
