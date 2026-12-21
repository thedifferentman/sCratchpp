#!/usr/bin/env node
// From repository root: node benchmark/nuklear/numeric.cjs strict.sb3 fast.sb3 ultra.sb3
// Set SCRATCH_RENDER to the vanilla scratch-render web bundle to test Scratch.
'use strict';
const fs = require('node:fs');
const assert = require('node:assert/strict');
const {chromium} = require(process.env.PW || 'playwright-core');
const vanilla = process.env.SCRATCH_RENDER;
const scripts = vanilla
    ? ['scratch-storage','scratch-svg-renderer','scratch-vm']
        .map(n => 'tests/node_modules/'+n+'/dist/web/'+n+'.js').concat(vanilla)
    : ['debugger/player/vendor/scaffolding-with-music.js', 'debugger/player/vendor/clippingblending.js'];

async function run(browser, path) {
    const page = await browser.newPage({viewport:{width:480,height:360}});
    try {
        await page.setContent('<body style="margin:0"><div id="stage" style="height:100vh"></div></body>');
        for (const path of scripts) await page.addScriptTag({path});
        const data = fs.readFileSync(path).toString('base64');
        return await page.evaluate(async ({data, vanilla}) => {
            const bytes = Uint8Array.from(atob(data), c => c.charCodeAt(0)).buffer;
            const stage = document.getElementById('stage');
            let vm, renderer, gl;
            if (vanilla) {
                const canvas = document.createElement('canvas');
                canvas.width=480;
                canvas.height=360;
                stage.appendChild(canvas);
                vm = new VirtualMachine();
                renderer = new ScratchRender(canvas);
                gl = renderer._gl;
                vm.attachRenderer(renderer);
                vm.attachStorage(new (ScratchStorage.ScratchStorage || ScratchStorage)());
                vm.attachV2BitmapAdapter(new ScratchSVGRenderer.BitmapAdapter());
                await vm.loadProject(bytes);
                vm.runtime.currentStepTime = vm.runtime.constructor.THREAD_STEP_INTERVAL_COMPATIBILITY;
            } else {
                const player = new Scaffolding.Scaffolding();
                player.setup();
                player.appendTo(stage);
                vm = player.vm;
                installClipExtension(vm);
                renderer = player.renderer;
                gl = renderer.gl;
                await player.loadProject(bytes);
                vm.setCompilerOptions({enabled:true,warpTimer:false});
                vm.setRuntimeOptions({fencing:true,miscLimits:true});
                renderer.setUseHighQualityRender(false);
            }
            const rt = vm.runtime;
            const sprite = rt.targets.find(t => !t.isStage);
            const status = Object.values(sprite.variables).find(v => v.name === '__scl_status');
            const stamp = renderer.penStamp;
            let pen;
            renderer.penStamp = function (...args) {
                pen = args[0];
                return stamp.apply(this,args);
            };
            const pixel = new Uint8Array(4);
            function sync() {
                gl.bindFramebuffer(gl.FRAMEBUFFER,null);
                gl.readPixels(0,0,1,1,gl.RGBA,gl.UNSIGNED_BYTE,pixel);
            }
            const images = {};
            function capture(name) {
                const skin = renderer._allSkins[pen];
                const [w,h] = skin._size;
                const rgba = new Uint8Array(w*h*4);
                gl.bindFramebuffer(gl.FRAMEBUFFER,skin._framebuffer.framebuffer);
                gl.readPixels(0,0,w,h,gl.RGBA,gl.UNSIGNED_BYTE,rgba);
                gl.bindFramebuffer(gl.FRAMEBUFFER,null);
                const chunks = [];
                for(let i=0;i<rgba.length;i+=8192)
                    chunks.push(String.fromCharCode(...rgba.subarray(i,i+8192)));
                images[name] = btoa(chunks.join(''));
            }
            async function frame(x,y,isDown=false) {
                await new Promise(requestAnimationFrame);
                vm.postIOData('mouse',{x,y,canvasWidth:480,canvasHeight:360,isDown});
                sync();
                const start = performance.now();
                let steps = 0;
                do {
                    rt._step();
                    if (++steps>1200) throw Error('No redraw yield, status '+status.value);
                } while (vanilla && !rt.threads.some(t=>t.status===1));
                if (!vanilla && !rt.threads.some(t=>t.isCompiled)) throw Error('Compiler off');
                renderer.draw();
                sync();
                const time = performance.now()-start;
                if(status.value!=='running') throw Error(status.value);
                await new Promise(resolve=>setTimeout(resolve,1));
                return time;
            }
            vm.greenFlag();
            const startup = await frame(12,12);
            capture('initial');
            await frame(246,256,true);
            const drag = [];
            for(let i=0;i<21;++i) {
                const ms = await frame(i%2?206:366,256,true);
                if(i>=6)drag.push(ms);
                if(i===4)capture('right');
                if(i===5)capture('left');
            }
            for(let i=0;i<6;++i)await frame(206,256,true);
            await frame(206,256);
            await frame(32,313,true);
            await frame(32,313);
            capture('unchecked');
            await frame(390,313,true);
            await frame(390,313);
            capture('centered');
            return {images,startup,drag:drag.sort((a,b)=>a-b)[7]};
        },{data,vanilla:Boolean(vanilla)});
    } finally {
        await page.close();
    }
}

(async () => {
    const files = process.argv.slice(2);
    assert(files.length,'Specify a baseline SB3 and optional variants');
    const browser = await chromium.launch({channel:process.env.CHANNEL || 'msedge'});
    try {
        let baseline;
        for(const path of files) {
            const result = await run(browser,path);
            baseline ??= result;
            const differences = {};
            for(const [key,image] of Object.entries(result.images)) {
                const a = Buffer.from(image,'base64'), b = Buffer.from(baseline.images[key],'base64');
                assert.equal(a.length,b.length);
                let n=0;
                for(let i=0;i<a.length;i+=4)if(a.readUInt32LE(i)!==b.readUInt32LE(i))++n;
                differences[key]=n;
            }
            assert(result.images.left !== result.images.right, 'Slider did not respond');
            console.log(path,{startup:result.startup,drag:result.drag,differences});
            if(!vanilla)assert(result.drag<=baseline.drag*1.5,'TurboWarp time budget exceeded');
        }
    } finally {
        await browser.close();
    }
})().catch(e=>{console.error(e);process.exitCode=1;});
