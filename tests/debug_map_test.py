"""Real Clang/frontend/backend test: sidecars must not change Scratch code."""
import argparse
import json
from pathlib import Path
import subprocess
import zipfile
import zlib


def check_slot_sites(blocks, points):
    # Check serialized reporters too. One procedures_call with three address
    # expressions still costs seven blocks, despite being one statement.
    seen = set()
    for block_id, point in points.items():
        op = point['op']
        if op not in {'add', 'sub', 'icmp', 'br', 'call', 'load', 'store', 'alloca', 'zext', 'select'}:
            continue
        site = blocks[block_id]
        assert site['opcode'] in ('procedures_call', 'data_replaceitemoflist'), (op, site)
        reporters = [blocks[v[1]] for v in site['inputs'].values() if isinstance(v[1], str)]
        assert len(reporters) <= 1, (op, site)
        for reporter in reporters:
            assert reporter['opcode'] == 'argument_reporter_string_number', reporter
            assert reporter['fields']['VALUE'][0] == 'frame', reporter
        seen.add(op)
    return seen


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--compiler', required=True)
    parser.add_argument('--clang', required=True)
    parser.add_argument('--output-dir', required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent
    output = Path(args.output_dir).resolve()
    output.mkdir(parents=True, exist_ok=True)
    source = root / 'tests/fixtures/debugger_program.cpp'
    bitcode = output / 'program.bc'
    subprocess.run([args.clang, '--target=x86_64-unknown-linux-gnu', '-O0', '-g',
                    '-fstandalone-debug', '-fno-exceptions', '-fno-rtti',
                    '-emit-llvm', '-c', str(source), '-o', str(bitcode)], check=True)
    plain = output / 'plain.sb3'
    project = output / 'program.sb3'
    debug = output / 'program.debug.json'
    for destination, extra in [(plain, ['--store']), (project, ['--debug-map', str(debug)])]:
        subprocess.run([args.compiler, str(bitcode), '--whole-program', '-o', str(destination), *extra], check=True)
    with zipfile.ZipFile(plain) as archive:
        assert all(item.compress_type == zipfile.ZIP_STORED for item in archive.infolist())
        expected = archive.read('project.json')
    with zipfile.ZipFile(project) as archive:
        actual = archive.read('project.json')
        assert archive.testzip() is None
        if archive.getinfo('project.json').compress_type == zipfile.ZIP_DEFLATED:
            assert project.stat().st_size < plain.stat().st_size
    assert expected == actual, 'Debug sidecar altered executable Scratch project'
    mapping = json.loads(debug.read_text(encoding='utf-8'))
    assert mapping['projectCrc32'] == f'{zlib.crc32(actual):08x}'
    assert mapping['schemaVersion'] == 1
    blocks = json.loads(actual)['targets'][1]['blocks']
    seen = check_slot_sites(blocks, mapping['points'])
    assert {'add', 'icmp', 'load', 'store', 'call', 'br'} <= seen, seen
    positions = set()
    for block_id, point in mapping['points'].items():
        assert block_id in blocks
        function = mapping['functions'][point['function']]
        assert point['instruction'] in function['instructions']
        assert blocks[block_id]['opcode'] != 'event_whenflagclicked'
        if point.get('file') and point.get('line'):
            positions.add(point['line'])
            assert Path(point['file']).resolve() == source.resolve()
    assert len(positions) >= 9, positions
    locals_ = [v['name'] for f in mapping['functions'].values() for v in f['variables']]
    assert all(name in locals_ for name in ('sum', 'i', 'n', 'value')), locals_
    print(f'Debug map: {len(mapping["points"])} execution points, {len(positions)} source lines; SB3 unchanged')
    # Different GEP constants and strides, switch rows and shuffle masks
    # must use data arguments rather than producing per-value procedures.
    table_project = output / 'parameterized.sb3'
    table_map = output / 'parameterized.debug.json'
    subprocess.run([args.compiler, str(root / 'tests/fixtures/parameterized.ll'),
                    '--debug-map', str(table_map), '-o', str(table_project)], check=True)
    with zipfile.ZipFile(table_project) as archive:
        target = json.loads(archive.read('project.json'))['targets'][1]
    blocks = target['blocks']
    names = [b['mutation']['proccode'].split()[0] for b in blocks.values()
             if b['opcode'] == 'procedures_prototype']
    for name in ('__scl_switch', '__scl_moves', '__scl_gep_index', '__scl_gep_offset'):
        assert names.count(name) == 1, name
    assert not any(name.startswith('__scl_rt_call_') for name in names)
    assert '__scl_tail_step' not in names and '__scl_dispatch' not in names
    points = json.loads(table_map.read_text(encoding='utf-8'))['points']
    branches = [blocks[k] for k, v in points.items() if v['op'] == 'switch']
    assert len(branches) == 1 and branches[0]['opcode'] == 'procedures_call'
    assert sum(isinstance(v[1], str) for v in branches[0]['inputs'].values()) <= 1
    # Large bodies exercise outlining: debug annotations must not affect the
    # AST size budget or cause extra helper procedures to be generated.
    large = output / 'outlined.cpp'
    large.write_text('volatile int total;\nint main() {\n' +
                     '\n'.join('total += 1;' for _ in range(120)) +
                     '\nreturn total == 120 ? 0 : 1;\n}\n', encoding='utf-8')
    large_bc = output / 'outlined.bc'
    subprocess.run([args.clang, '--target=x86_64-unknown-linux-gnu', '-O0', '-g',
                    '-emit-llvm', '-c', str(large), '-o', str(large_bc)], check=True)
    for name, flags in [('outlined-plain', []), ('outlined-debug', ['--debug-map', str(output / 'outlined.debug.json')])]:
        subprocess.run([args.compiler, str(large_bc), '--whole-program', '-o',
                        str(output / (name + '.sb3')), *flags], check=True)
    with zipfile.ZipFile(output / 'outlined-plain.sb3') as a, zipfile.ZipFile(output / 'outlined-debug.sb3') as b:
        assert a.read('project.json') == b.read('project.json'), 'Debug metadata changed chunk outlining'
        blocks = json.loads(b.read('project.json'))['targets'][1]['blocks']
    points = json.loads((output / 'outlined.debug.json').read_text(encoding='utf-8'))['points']
    check_slot_sites(blocks, points)
    additions = [blocks[k] for k, point in points.items() if point['op'] == 'add']
    assert len(additions) >= 120
    assert len({site['mutation']['proccode'] for site in additions}) == 1
    print('Large outlined function: executable project unchanged, additions share one entry')


if __name__ == '__main__':
    main()
