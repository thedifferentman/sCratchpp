// Run the same SB3 in compiled TurboWarp (with and without fencing) and Scratch.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const {chromium} = require(process.env.PW || 'playwright-core');
const scratchScripts = ['scratch-storage','scratch-svg-renderer','scratch-vm']
    .map(n => 'tests/node_modules/'+n+'/dist/web/'+n+'.js')
    .concat('build/font-compat/package/dist/web/scratch-render.js');

async function render(browser, path, mode, q) {
    const scratch = mode === 'scratch';
    const page = await browser.newPage({viewport:{width:480*q,height:360*q}});
    try {
        await page.setContent('<body style="margin:0"><div id="stage" style="height:100vh"></div></body>');
        for (const path of scratch ? scratchScripts : ['debugger/player/vendor/scaffolding-with-music.js'])
            await page.addScriptTag({path});
        const data = fs.readFileSync(path).toString('base64');
        const result = await page.evaluate(async ({data, scratch, mode, q, bench}) => {
            const bytes = Uint8Array.from(atob(data), c => c.charCodeAt(0)).buffer;
            const stage = document.querySelector('#stage');
            let vm, r;
            if (scratch) {
                const canvas = document.createElement('canvas');
                canvas.width=480; canvas.height=360; stage.appendChild(canvas);
                vm = new VirtualMachine();
                r = new ScratchRender(canvas);
                vm.attachRenderer(r);
                vm.attachStorage(new (ScratchStorage.ScratchStorage || ScratchStorage)());
                vm.attachV2BitmapAdapter(new ScratchSVGRenderer.BitmapAdapter());
                await vm.loadProject(bytes);
                vm.runtime.currentStepTime = vm.runtime.constructor.THREAD_STEP_INTERVAL_COMPATIBILITY;
            } else {
                const player = new Scaffolding.Scaffolding();
                player.setup(); player.appendTo(stage);
                vm = player.vm; r = player.renderer;
                await player.loadProject(bytes);
                vm.setCompilerOptions({enabled:true,warpTimer:false});
                // Keep pen width limits identical on both sides of the comparison.
                vm.setRuntimeOptions({fencing:mode==='fenced', miscLimits:true});
                r.setUseHighQualityRender(q > 1);
                // Diagnostic control only. A clipped viewport changes floating
                // point rounding in the fisheye shader, independently of motion.
                if (mode==='clipped') r.offscreenTouching=false;
            }
            for (let i=0; Object.values(r._allSkins).some(s=>s?._svgImage && !s._svgImageLoaded); i++) {
                if (i>180) throw Error('SVG load timeout');
                await new Promise(requestAnimationFrame);
            }
            const rt = vm.runtime, gl = r.gl || r._gl;
            const sprite = rt.targets.find(t => !t.isStage);
            const vars = Object.values(sprite.variables);
            const get = name => vars.find(v => v.name===name)?.value;
            const run = () => {
                vm.greenFlag();
                if (!scratch && !rt.threads.some(t=>t.isCompiled)) throw Error('compiler off');
                let steps=0;
                do {
                    rt._step();
                    if (++steps>2000) throw Error('timeout');
                } while (rt.threads.some(t=>!t.updateMonitor));
                if (get('__scl_status')!=='done') throw Error('VM '+get('__scl_status'));
                r.draw();
            };
            const trace = [], original = {};
            let pen;
            for (const method of ['penLine','penPoint','penStamp']) {
                original[method] = r[method];
                r[method] = function(id, arg, ...coords) {
                    pen = r._allSkins[id];
                    const values = method==='penStamp' ?
                        [sprite.currentCostume,sprite.x,sprite.y,sprite.size,sprite.direction] : coords;
                    trace.push([method,...values.map(n=>Math.round(n*1e6)/1e6)]);
                    return original[method].call(this,id,arg,...coords);
                };
            }
            run();
            Object.assign(r,original);
            const [w,h] = pen._size;
            if (w!==q*480 || h!==q*360) throw Error('unexpected resolution');
            const pixels = new Uint8Array(w*h*4);
            gl.bindFramebuffer(gl.FRAMEBUFFER,pen._framebuffer.framebuffer);
            gl.readPixels(0,0,w,h,gl.RGBA,gl.UNSIGNED_BYTE,pixels);
            gl.bindFramebuffer(gl.FRAMEBUFFER,null);
            if (gl.getError()) throw Error('GL error');
            const canvas = document.createElement('canvas');
            canvas.width=w; canvas.height=h;
            const ctx = canvas.getContext('2d');
            ctx.putImageData(new ImageData(new Uint8ClampedArray(pixels.buffer),w,h),0,0);
            const sync = () => gl.readPixels(0,0,1,1,gl.RGBA,gl.UNSIGNED_BYTE,pixels);
            const samples=[];
            if (bench && !scratch) {
                for (let i=0;i<62;i++) {
                    await new Promise(requestAnimationFrame);
                    sync(); const t=performance.now(); run(); sync();
                    if (i>=21) samples.push(performance.now()-t);
                }
            }
            return {trace,free:Number(get('__scl_sh_free')),zoom:Number(get('__scl_sh_zoom')),
                median:samples.sort((a,b)=>a-b)[20],
                png:canvas.toDataURL().split(',')[1]};
        },{data,mode,scratch,q,bench:!!process.env.BENCH && mode!=='clipped'});
        const prefix=path.slice(0,-4)+'-'+mode+'-'+q;
        fs.writeFileSync(prefix+'.png',Buffer.from(result.png,'base64'));
        fs.writeFileSync(prefix+'.json',JSON.stringify(result.trace));
        console.log(prefix,result.free,result.zoom,result.trace.length,result.median);
        return result;
    } finally { await page.close(); }
}

(async()=>{
    const browser=await chromium.launch({channel:process.env.CHANNEL || 'msedge'});
    try {
        const path=process.argv[2] || 'build/shapes/fence/build/project.sb3';
        const q=Number(process.env.SCALE || 1);
        const base=await render(browser,process.argv[3] || path,'free',q);
        if (!process.argv[3]) assert.equal(base.free,1);
        if (!process.argv[2]) assert.equal(base.zoom,q);
        const fenced=await render(browser,path,'fenced',q);
        const scratch=q===1 ? await render(browser,path,'scratch',q) : null;
        for (const other of [fenced,scratch].filter(Boolean)) {
            assert.equal(other.free,0);
            assert.equal(other.zoom,base.zoom);
            assert.deepEqual(other.trace,base.trace);
        }
        if (scratch) assert.ok(scratch.png===fenced.png,'Scratch pixel mismatch');
        if (base.png!==fenced.png) {
            const control=await render(browser,process.argv[3] || path,'clipped',q);
            assert.ok(control.png===fenced.png,'fenced pixel mismatch with matching viewport');
            console.log('Identical with matching pen viewport.');
        }
        if (process.env.BENCH) assert.ok(fenced.median<=base.median*1.5,'performance regression');
    } finally { await browser.close(); }
})().catch(err=>{console.error(err);process.exitCode=1;});
