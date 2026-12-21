#!/usr/bin/env node
'use strict';
// Run from the repository root after installing tests/ dependencies.
// node benchmark/loop_backend.cjs <baseline-compiler> <candidate-compiler>
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {execFileSync} = require('node:child_process');
const deps = require('node:module').createRequire(path.resolve(__dirname, '../tests/vm_runner.cjs'));
const Storage = deps('scratch-storage');
const Zip = deps('jszip');
// --extended runs the second batch of loop benchmarks. --turbowarp-only
// uses longer runs for the TurboWarp performance gate.
const instructions = process.argv.includes('--instructions');
const exceptions = process.argv.includes('--exceptions');
const floats = process.argv.includes('--float');
const modes = process.argv.includes('--numeric');
const slots = process.argv.includes('--slots') || modes;
const variant = process.env.NUMERIC_MODE || 'fast';
const flags = ['--integer-mode',process.env.INTEGER_MODE || variant,'--float-mode',process.env.FLOAT_MODE || variant];
const extended = process.argv.includes('--extended');
const turboOnly = process.argv.includes('--turbowarp-only');
// Give short kernels enough time to reach steady state before sampling.
const longRun = turboOnly && (slots || process.argv.includes('--long'));
const iterations = instructions ? (turboOnly ? 8192 : 64) : floats ? (turboOnly ? 128 : 4) : slots ? (turboOnly ? 32768 : 128)
    : extended ? (longRun ? 8192 : turboOnly ? 2048 : 64) : 400;
const output = path.resolve(__dirname, modes ? '../build/modes/bench-'+flags[1]+'-'+flags[3] : instructions ? '../build/instruction-benchmark' : exceptions ? '../build/exception-benchmark' : floats ? '../build/float-benchmark' : slots ? '../build/slot-benchmark' : extended ? '../build/loop-extended' : '../build/loop-review');
const header = `target datalayout = "e-p:64:64-i64:64-n8:16:32:64-S128"
define i32 @main() {
entry:
  br label %loop
loop:
  %i = phi i32 [0, %entry], [%next, %loop]`;
const end = `  %next = add i32 %i, 1
  %done = icmp eq i32 %next, ${iterations}
  br i1 %done, label %exit, label %loop
exit:`;

// Compare the original scalarized fixed-vector path with the lane loop.
// The accumulation also checks that every iteration reads the prior vector.
function floatCases() {
    const cases = {};
    for (const n of [2, 16]) {
        const vector = `<${n} x float>`;
        const ones = '<' + Array(n).fill('float 1.0').join(', ') + '>';
        for (const op of ['fadd', 'fneg', 'fcmp']) {
            const cmp = op === 'fcmp';
            const type = cmp ? `<${n} x i1>` : vector;
            const operation = cmp ? `fcmp olt ${vector} zeroinitializer, ${ones}`
                : op === 'fneg' ? `fneg ${vector} %x` : `fadd ${vector} %x, ${ones}`;
            const initial = op === 'fneg' ? ones : 'zeroinitializer';
            cases[op + n] = [`${header}
  ${cmp ? '' : `%x = phi ${vector} [${initial}, %entry], [%p, %loop]`}
  %p = ${operation}
${end}
  %lane = extractelement ${type} %p, i32 ${n-1}
  %result = ${cmp ? 'zext i1' : 'fptosi float'} %lane to i32
  ret i32 %result
}`, op === 'fadd' ? iterations : 1];
        }
    }
    return cases;
}

function product(bits) {
    const a = 123456789123456789n, b = 987654321987654321n;
    let expected = a;
    for (let i = 0; i < iterations; i++) expected = BigInt.asUintN(bits, expected * b);
    return [`${header}
  %x = phi i${bits} [${a}, %entry], [%p, %loop]
  %p = mul i${bits} %x, ${b}
${end}
  %ok = icmp eq i${bits} %p, ${expected}
  %r = zext i1 %ok to i32
  ret i32 %r
}`, 1];
}

function vector() {
    const ones = Array(16).fill('i32 1').join(', ');
    return [`${header}
  %x = phi <16 x i32> [zeroinitializer, %entry], [%p, %loop]
  %j = urem i32 %i, 16
  %v = insertelement <16 x i32> %x, i32 %i, i32 %j
  %p = add <16 x i32> %v, <${ones}>
${end}
  %r = extractelement <16 x i32> %p, i32 0
  ret i32 %r
}`, iterations];
}

function shift() {
    let expected = 12345n;
    for (let i = 0; i < iterations; i++)
        expected = BigInt.asUintN(128, (expected << 19n) | (expected >> 109n));
    return [`${header}
  %x = phi i128 [12345, %entry], [%p, %loop]
  %a = shl i128 %x, 19
  %b = lshr i128 %x, 109
  %p = or i128 %a, %b
${end}
  %ok = icmp eq i128 %p, ${expected}
  %r = zext i1 %ok to i32
  ret i32 %r
}`, 1];
}

// Keep inputs opaque to constant folding. Exercise a single operation per
// iteration, checking the last result outside the timed LLVM loop.
function extendedCases() {
    const cases = {};
    const test = (name, globals, init, op, check) => {
        cases[name] = [header.replace('define', globals + '\ndefine').replace('entry:', 'entry:\n' + init)
            + '\n  %v = ' + op + '\n' + end + '\n' + check + '\n  %r = zext i1 %ok to i32\n  ret i32 %r\n}', 1];
    };
    for (const bits of [64,128]) {
        const t = 'i' + bits;
        const a = (1n << BigInt(bits-1)) + 98345123n;
        for (const [op,b,expected] of [
            ['add', 17, a+17n], ['sub', 17, a-17n], ['udiv', 257, a/257n],
            ['shl', 17, a<<17n], ['ashr', 1, BigInt.asIntN(bits,a)>>1n]
        ]) test(op+bits, `@a = global ${t} ${a}\n@b = global ${t} ${b}`,
            `  %x = load volatile ${t}, ptr @a\n  %y = load volatile ${t}, ptr @b`,
            `${op} ${t} %x, %y`, `  %ok = icmp eq ${t} %v, ${BigInt.asUintN(bits,expected)}`);
    }
    const mask = '<16 x i1>', vector = '<16 x i32>';
    const globals = '@m = global i16 32\n@i = global i32 5';
    const init = `  %m = load volatile ${mask}, ptr @m\n  %j = load volatile i32, ptr @i`;
    test('extract', globals, init, `extractelement ${mask} %m, i32 %j`, '  %ok = icmp eq i1 %v, true');
    test('insert', globals, init, `insertelement ${mask} %m, i1 false, i32 %j`,
        `  %bits = bitcast ${mask} %v to i16\n  %ok = icmp eq i16 %bits, 0`);
    const data = `@a = global ${vector} <${Array(16).fill('i32 3').join(', ')}>`;
    const load = `  %x = load volatile ${vector}, ptr @a`;
    test('gep', data, load, `getelementptr i32, ptr @a, ${vector} %x`,
        '  %p = extractelement <16 x ptr> %v, i32 15\n  %ok = icmp eq ptr %p, getelementptr (i32, ptr @a, i32 3)');
    const reduce = 'i32 @llvm.vector.reduce.add.v16i32';
    test('reduce', data+'\ndeclare '+reduce+'('+vector+')', load, `call ${reduce}(${vector} %x)`, '  %ok = icmp eq i32 %v, 48');
    const last = (ty, n) => `  %x15 = extractelement ${ty} %v, i32 15\n  %ok = icmp eq i32 %x15, ${n}`;
    const cmp = vector + ' @llvm.scmp.v16i32.v16i32';
    test('compare', data+`\ndeclare ${cmp}(${vector}, ${vector})`, load,
        `call ${cmp}(${vector} %x, ${vector} zeroinitializer)`, last(vector, 1));
    const pop = vector + ' @llvm.ctpop.v16i32';
    test('popcount', data+`\ndeclare ${pop}(${vector})`, load, `call ${pop}(${vector} %x)`, last(vector, 2));
    const masked = vector + ' @llvm.masked.load.v16i32.p0';
    test('masked', data+`\n@bits = global i16 -21846\ndeclare ${masked}(ptr, ${mask}, ${vector})`,
        `  %m = load volatile ${mask}, ptr @bits`,
        `call ${masked}(ptr @a, ${mask} %m, ${vector} zeroinitializer)`, last(vector, 3));
    test('oddInsert', '@j = global i32 7', '  %j = load volatile i32, ptr @j',
        'insertelement <8 x i3> zeroinitializer, i3 7, i32 %j',
        '  %bits = bitcast <8 x i3> %v to i24\n  %ok = icmp eq i24 %bits, 14680064');
    return cases;
}

// Compare the cost of passing frame offsets at real instruction sites.
// Each loop carries a live value. Direct calls also change the guest frame.
function slotCases() {
    const cases = {};
    const add = '  %v = add i32 %x, %i';
    const sum = iterations * (iterations - 1) / 2;
    function test(name, body, expected, prelude = '', setup = '') {
        const source = header.replace('define', prelude+'\ndefine').replace('entry:', 'entry:\n'+setup);
        cases[name] = [`${source}
  %x = phi i32 [0, %entry], [%v, %loop]
${body}
${end}
  ret i32 %v
}`, expected];
    }
    test('scalar', add, sum);
    if (modes) {
        test('local', `  %s = add i32 %x, %i
  store i32 %s, ptr %p
  %v = load i32, ptr %p`, sum, '', '  %p = alloca i32');
        for (const type of ['float','double']) {
            const count = turboOnly ? 512 : 16;
            cases[type] = [`${header}
  %x = phi ${type} [0.0, %entry], [%v, %loop]
  %s = fadd ${type} %x, 1.5
  %v = fmul ${type} %s, 1.0
${end.replace(String(iterations), String(count))}
  %int = fptosi ${type} %v to i32
  ret i32 %int
}`,count*1.5];
        }
    }
    test('gepOffset', `  %p = getelementptr i8, ptr %base, i64 -7
  %y = ptrtoint ptr %p to i32
  %v = add i32 %x, %y`, 93*iterations, '@ptr = global ptr inttoptr (i64 100 to ptr)',
        '  %base = load volatile ptr, ptr @ptr');
    test('gepIndex', `  %p = getelementptr i16, ptr null, i32 %i
  %y = ptrtoint ptr %p to i32
  %v = add i32 %x, %y`, 2*sum);
    for (const bits of [32,64]) {
        test('constShift'+bits, `  %a = lshr i${bits} %val, 9
  %b = shl i${bits} %a, 1
  %v = ${bits===32?'add i32 %b, 0':'trunc i64 %b to i32'}`, 8,
            `@in = global i${bits} 2048`, `  %val = load volatile i${bits}, ptr @in`);
    }
    test('switch', `  %key = and i32 %i, 3
  switch i32 %key, label %join [i32 0, label %zero
                              i32 1, label %one
                              i32 2, label %two]
zero:
  br label %join
one:
  br label %join
two:
  br label %join
join:
  %delta = phi i32 [1, %zero], [2, %one], [3, %two], [4, %loop]
  %v = add i32 %x, %delta`, iterations*2.5);
    cases.switch[0] = cases.switch[0].replaceAll(', %loop]', ', %join]').replace('[4, %join]', '[4, %loop]');
    test('memory', `  %s = add i32 %x, %i
  store volatile i32 %s, ptr %p
  %v = load volatile i32, ptr %p`, sum, '@data = global [2 x i32] zeroinitializer',
        '  %p = getelementptr i32, ptr @data, i32 1');
    test('branch', `  %flag = icmp ult i32 %i, ${iterations/2}
  br i1 %flag, label %left, label %right
left:
  %l = add i32 %x, 1
  br label %join
right:
  %r = add i32 %x, 3
  br label %join
join:
  %v = phi i32 [%l, %left], [%r, %right]`, 2 * iterations);
    cases.branch[0] = cases.branch[0].replaceAll(', %loop]', ', %join]');
    test('call', '  %v = call i32 @sum(i32 %x, i32 %i)', sum,
        `define i32 @sum(i32 %x, i32 %i) {
${add}
  ret i32 %v
}`);
    test('indirect', '  %v = call i32 %fn(i32 %x, i32 %i)', sum,
        `@fn = global ptr @sum
define i32 @sum(i32 %x, i32 %i) {
${add}
  ret i32 %v
}`, '  %fn = load volatile ptr, ptr @fn');
    return cases;
}

// Older compilers reject these opcodes. Compare with the same guest
// computation expressed as ordinary IR in the single-threaded VM.
function instructionCases() {
    const cases = {};
    const kernel = (globals, body) => `${header.replace('define', globals+'\ndefine')}
  %sum = phi i32 [0, %entry], [%total, %loop]
${body}
  %total = add i32 %sum, %old
${end}
  ret i32 %total
}`;
    const pointer = '  %p = getelementptr i8, ptr null, i32 %i';
    const convert = (op, p) => `  %addr = ${op} ptr %${p} to i64
  %old = trunc i64 %addr to i32`;
    cases.pointerHints = [kernel(`declare void @llvm.prefetch.p0(ptr, i32 immarg, i32 immarg, i32 immarg)
declare ptr @llvm.launder.invariant.group.p0(ptr)
declare ptr @llvm.strip.invariant.group.p0(ptr)`, `${pointer}
  call void @llvm.prefetch.p0(ptr %p, i32 0, i32 3, i32 1)
  %fresh = call ptr @llvm.launder.invariant.group.p0(ptr %p)
  %raw = call ptr @llvm.strip.invariant.group.p0(ptr %fresh)
${convert('ptrtoaddr','raw')}`), iterations*(iterations-1)/2, kernel('', pointer+'\n'+convert('ptrtoint','p'))];
    for (const op of ['uinc_wrap','udec_wrap','usub_cond','usub_sat']) {
        const inc = op === 'uinc_wrap', dec = op === 'udec_wrap';
        const limit = inc || dec ? 127 : 3;
        const start = inc || dec ? 0 : iterations*2;
        const global = `@word = global i32 ${start}`;
        let x = start, expected = 0;
        for (let i=0; i<iterations; i++) {
            expected += x;
            if (inc) x = (x+1) % (limit+1);
            else if (dec) x = x ? x-1 : limit;
            else if (x >= limit) x -= limit;
            else if (op === 'usub_sat') x = 0;
        }
        const condition = dec ? `  %zero = icmp eq i32 %old, 0
  %above = icmp ugt i32 %old, ${limit}
  %reset = or i1 %zero, %above` : `  %reset = icmp ${inc?'uge':'ult'} i32 %old, ${limit}`;
        const fallback = dec ? limit : op === 'usub_cond' ? '%old' : 0;
        cases[op] = [kernel(global, `  %old = atomicrmw volatile ${op} ptr @word, i32 ${limit} monotonic`),
            expected, kernel(global, `  %old = load volatile i32, ptr @word
${condition}
  %step = ${inc?'add':'sub'} i32 %old, ${inc||dec?1:limit}
  %value = select i1 %reset, i32 ${fallback}, i32 %step
  store volatile i32 %value, ptr @word`)];
    }
    return cases;
}

async function measure(engine, data, expected, pair) {
    const VM = deps(engine + '-vm'), vm = new VM();
    vm.attachStorage(new (Storage.ScratchStorage || Storage)());
    vm.setCompatibilityMode(true);
    vm.setTurboMode(true);
    if (engine === 'turbowarp') {
        vm.setCompilerOptions({enabled:true, warpTimer:false});
        vm.on('COMPILE_ERROR', (_, error) => { throw error; });
    }
    try {
        vm.start();
        await vm.loadProject(data);
        const target = vm.runtime.targets.find(t => !t.isStage);
        const vars = Object.fromEntries(Object.values(target.variables).map(v => [v.name, v]));
        const samples = [];
        // Sample both versions in alternating order on a warmed VM. This
        // keeps CPU frequency changes from skewing the two separate medians.
        let ready;
        if (pair) {
            ready = pair.length;
            pair.push(null);
        }
        const warmup = longRun ? 12 : 5;
        const runs = longRun ? 15 : 7;
        for (let k = 0; k < warmup + runs; k++) {
            if (pair) await pair.turn(ready, k);
            const start = performance.now();
            vm.greenFlag();
            if (engine === 'turbowarp') assert(vm.runtime.threads.some(t => t.isCompiled));
            do {
                vm.runtime._step();
                if (performance.now() - start > 30000) throw Error('execution timeout');
            } while (vm.runtime.threads.some(t => !t.updateMonitor));
            if (k >= warmup) samples.push(performance.now() - start);
            assert.equal(vars.__scl_status.value, 'done');
            assert.equal(Number(vars.exit_code.value), expected);
            if (pair) pair.finish();
        }
        return {medianMs: samples.slice().sort((a,b) => a-b)[Math.floor(runs/2)], samples};
    } finally {
        vm.stopAll();
        vm.quit();
    }
}

// Subtract a matched load/store control to measure first-use cost,
// including new shared helpers but excluding common VM initialization.
async function sizes(before, after) {
    const m = '<16 x i1>', v = '<16 x i32>';
    const cases = [
        ...['add','sub','udiv','shl'].map(op => ['i128', 'i128', op+' i128 %x, %y']),
        [m, 'i1', `extractelement ${m} %x, i32 %idx`],
        [m, m, `insertelement ${m} %x, i1 true, i32 %idx`],
        [v, '<16 x ptr>', `getelementptr i32, ptr @a, ${v} %x`],
        [v, 'i32', `call i32 @llvm.vector.reduce.add.v16i32(${v} %x)`,
            `declare i32 @llvm.vector.reduce.add.v16i32(${v})`]
    ];
    const input = path.join(output, 'size.ll'), file = path.join(output, 'size.sb3');
    for (const [source, dest, op, declaration = ''] of cases) {
        const counts = [];
        for (const compiler of [before, after]) {
            const blocks = [];
            for (const enabled of [false, true]) {
                fs.writeFileSync(input, `target datalayout = "e-p:64:64-i64:64-n8:16:32:64-S128"
@a = global [256 x i8] zeroinitializer
${declaration}
define i32 @main() {
  %x = load volatile ${source}, ptr @a
  %y = load volatile ${source}, ptr @a
  %idx = load volatile i32, ptr @a
  ${enabled ? '%v = '+op : ''}
  store volatile ${dest} ${enabled ? '%v' : 'zeroinitializer'}, ptr @a
  ret i32 0
}
`);
                execFileSync(compiler, [input, '-o', file]);
                const zip = await Zip.loadAsync(fs.readFileSync(file));
                const project = JSON.parse(await zip.file('project.json').async('string'));
                blocks.push(Object.keys(project.targets[1].blocks).length);
            }
            counts.push(blocks[1] - blocks[0]);
        }
        console.log('%s', op, counts[0], counts[1], (100 * (1 - counts[1]/counts[0])).toFixed(1)+'%');
    }
}

async function main() {
    const [before, after] = process.argv.slice(2);
    assert(before && after, 'Expected two compiler paths');
    fs.mkdirSync(output, {recursive:true});
    if (process.argv.includes('--sizes')) return sizes(before, after);
    const results = [];
    const cases = instructions ? instructionCases() : exceptions ? {direct:[null,42], indirect:[null,42], cleanup:[null,42]} : floats ? floatCases() : slots ? slotCases() : extended ? extendedCases() : {mul64:product(64), mul128:product(128), shift128:shift(), vector:vector()};
    for (const [name, [source, expected, baseline]] of Object.entries(cases)) {
        if (process.env.CASES && !new RegExp(process.env.CASES).test(name)) continue;
        const pending = [];
        for (const [version, compiler] of Object.entries({before, after})) {
            const input = path.join(output, name + (baseline ? version : '') + '.ll');
            if (!exceptions) fs.writeFileSync(input, (baseline && version === 'before' ? baseline : source) + '\n');
            const file = path.join(output, name + version + '.sb3');
            if (exceptions) {
                const sdk = path.resolve(process.argv[process.argv.indexOf('--exceptions') + 1]);
                const manifest = JSON.parse(fs.readFileSync(path.join(sdk,'manifest.json'), 'utf8'));
                const clang = process.env.SCRATCH_CLANG || 'clang++';
                const resource = execFileSync(clang,['-print-resource-dir'],{encoding:'utf8'}).trim();
                const enabled = version === 'after';
                const flags = manifest.compile_flags.map(f => enabled && f === '-fno-exceptions' ? '-fexceptions' : f);
                const includes = [...manifest.include_dirs.map(d => path.join(sdk,d)),path.join(resource,'include')];
                const bc = file + '.bc';
                execFileSync(clang, [...flags,...includes.flatMap(d => ['-isystem',d]),'-O2','-std=c++17',
                    '-DMODE=' + (Object.keys(cases).indexOf(name)+1),'-emit-llvm','-c',
                    path.join(__dirname,'exception_path.cpp'),'-o',bc]);
                const libs = enabled ? manifest.exception_bitcode : manifest.bitcode;
                execFileSync(compiler,[bc,...libs.map(f => path.join(sdk,f)),'--whole-program',
                    '--passes','default<Oz>,mergefunc','--memory','65536','-o',file]);
            } else execFileSync(compiler, [input, ...(modes && version === 'after' ? flags : []), '--memory', modes ? '16384' : floats ? '16384' : '4096', '-o', file]);
            const data = fs.readFileSync(file);
            const zip = await Zip.loadAsync(data);
            const project = JSON.parse(await zip.file('project.json').async('string'));
            const blocks = project.targets.reduce((n,t) => n + Object.keys(t.blocks).length, 0);
            for (const engine of (turboOnly ? ['turbowarp'] : ['scratch', 'turbowarp'])) {
                pending.push({name,version,engine,blocks,data});
            }
        }
        for (const engine of new Set(pending.map(x=>x.engine))) {
            const entries = pending.filter(x=>x.engine===engine);
            const run = async ({data,...row}, pair) => {
                const timing = await measure(engine, data, expected, pair);
                results.push({...row, ...timing});
                console.log(name, row.version, engine, row.blocks, timing.medianMs.toFixed(3));
            };
            if (!modes || !turboOnly) {
                for (const entry of entries) await run(entry);
            } else {
                const pair = [];
                let count = 0;
                function next() {
                    const id = [0,1,1,0][count % 4];
                    const wake = pair[id];
                    if (wake) {pair[id] = null; wake();}
                }
                pair.turn = id => new Promise(resolve => {pair[id]=resolve; next();});
                pair.finish = () => {count++; next();};
                await Promise.all(entries.map(entry=>run(entry,pair)));
            }
        }
    }
    assert(results.length, 'No matching benchmarks');
    const report = instructions || slots || extended ? {iterations, results} : results;
    fs.writeFileSync(path.join(output, turboOnly ? 'turbo.json' : 'results.json'), JSON.stringify(report, null, 2) + '\n');
    if (turboOnly) {
        for (const after of results.filter(r => r.version === 'after')) {
            const before = results.find(r => r.version === 'before' && r.name === after.name);
            assert(after.medianMs <= 1.5 * before.medianMs,
                `${after.name} exceeded the TurboWarp time budget (${(after.medianMs/before.medianMs).toFixed(2)}x)`);
        }
    }
}
main().catch(error => { console.error(error); process.exitCode = 1; });
