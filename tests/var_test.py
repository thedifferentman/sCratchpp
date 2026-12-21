"""Native one-cell var, exercised through Clang optimization and both real VMs."""
import argparse
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from build_stdlib import compiler_flags

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--compiler', required=True)
    p.add_argument('--clang', required=True)
    p.add_argument('--sdk', required=True)
    p.add_argument('--node', default='node')
    p.add_argument('--output-dir', default=str(ROOT / 'build/validation/var'))
    p.add_argument('--package', default=str(ROOT / 'include/var'))
    p.add_argument('--levels', default='0,2,3')
    p.add_argument('--passes', help='override the final LLVM pipeline for the selected source levels')
    a = p.parse_args()
    out = Path(a.output_dir).resolve(); out.mkdir(parents=True, exist_ok=True)
    package = Path(a.package).resolve(); sdk = Path(a.sdk).resolve()
    manifest = json.loads((sdk / 'manifest.json').read_text(encoding='utf-8'))
    report = {'results': [], 'commands': []}
    def run(command, timeout=240):
        command = list(map(str, command)); report['commands'].append(command)
        r = subprocess.run(command, cwd=ROOT, capture_output=True, text=True,
                           encoding='utf-8', errors='replace', timeout=timeout)
        if r.returncode: raise RuntimeError(r.stdout[-4000:] + '\n' + r.stderr[-4000:])
        return r.stdout
    try:
        for level in a.levels.split(','):
            inputs = []
            for source in [ROOT / 'tests/var.cpp', package / 'var.cpp']:
                bc = out / ('test' if source.parent == ROOT / 'tests' else 'library')
                bc = bc.with_name(bc.name + '-O' + level + '.bc')
                run([a.clang, *compiler_flags(a.clang, sdk), '-std=c++17', '-O' + level,
                     '-fno-elide-constructors', '-I', package / 'include', '-emit-llvm', '-c', source, '-o', bc])
                inputs.append(bc)
            sb3 = out / ('var-O' + level + '.sb3')
            command = [a.compiler, *inputs, *[sdk / b for b in manifest.get('core_bitcode', manifest['bitcode'])],
                       '--whole-program', '--memory', '200000', '-o', sb3]
            if a.passes: command += ['--passes', a.passes]
            elif level != '0': command += ['--passes', 'default<O' + level + '>']
            run(command)
            for vm in ['scratch', 'turbowarp']:
                result = json.loads(run([a.node, ROOT / 'tests/vm_runner.cjs', sb3,
                                         '--vm', vm, '--timeout', '180000', '--list-limit', '0']).strip().splitlines()[-1])
                report['results'].append({'optimization': level, **result})
                if result.get('status') != 'completed' or result.get('variables', {}).get('__scl_status') != 'done' or result['variables'].get('exit_code') != 0:
                    raise RuntimeError(f'O{level} {vm} failed: {result.get("status")} / {result.get("variables")}')
                print(f'var O{level}: {vm} passed', flush=True)
        report['status'] = 'passed'
    except Exception as e:
        report['status'] = 'failed'; report['error'] = str(e); print(str(e), file=sys.stderr)
    (out / 'report.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    return report['status'] != 'passed'

if __name__ == '__main__': sys.exit(main())
