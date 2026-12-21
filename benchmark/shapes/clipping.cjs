// From the repository root, after running clipping.py.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const {chromium} = require(process.env.PW || 'playwright-core');

async function test(browser, mode, scale) {
    const page = await browser.newPage({offline: true, viewport: {width: 480*scale, height: 360*scale}});
    try {
        await page.setContent('<body style="margin:0"><div id="stage" style="height:100vh"></div></body>');
        for (const name of ['scaffolding-with-music', 'clippingblending'])
            await page.addScriptTag({path: 'debugger/player/vendor/' + name + '.js'});
        const data = fs.readFileSync('build/nk-clip/probe-' + mode + '/build/project.sb3').toString('base64');
        const result = await page.evaluate(async ({data, scale, mode}) => {
            const p = new Scaffolding.Scaffolding();
            p.setup();
            p.appendTo(document.querySelector('#stage'));
            const {vm,renderer:r} = p, rt = vm.runtime, gl = r.gl;
            vm.extensionManager.securityManager.canLoadExtensionFromProject = async () => false;
            installClipExtension(vm);
            await p.loadProject(Uint8Array.from(atob(data), c => c.charCodeAt(0)).buffer);
            vm.setCompilerOptions({enabled:true, warpTimer:false});
            r.setUseHighQualityRender(scale > 1);
            const w=480*scale, h=360*scale;
            vm.greenFlag();
            async function frame() {
                await new Promise(requestAnimationFrame);
                rt._step();
                if (!rt.threads.some(t => t.isCompiled)) throw Error('Expected a compiled frame');
                r.draw();
                const skin = r._allSkins[r._penSkinId];
                if (skin._size[0]!==w || skin._size[1]!==h) throw Error('Wrong pen resolution');
                const buf = new Uint8Array(w*h*4);
                gl.bindFramebuffer(gl.FRAMEBUFFER,skin._framebuffer.framebuffer);
                gl.readPixels(0,0,w,h,gl.RGBA,gl.UNSIGNED_BYTE,buf);
                gl.bindFramebuffer(gl.FRAMEBUFFER,null);
                if (gl.getError()) throw Error('WebGL error');
                return new Uint32Array(buf.buffer);
            }
            const ref = await frame(), errors = [], ink = [];
            for(let y=30; y<=330; y+=25) {
                let count=0;
                for(let j=(y-12)*scale; j<(y+12)*scale; j++)
                    for(let i=200*scale; i<280*scale; i++) if(ref[j*w+i]) count++;
                if (!count) throw Error('Empty reference row ' + y);
                ink.push(count);
            }
            for(const phase of ['inside','crossing','empty','restored']) {
                const actual=await frame();
                let diff=0;
                for(let i=0;i<ref.length;i++) {
                    const keep=phase==='inside'||phase==='restored'||
                        (phase==='crossing' && mode==='turbowarp' && i%w>=w/2);
                    if (actual[i] !== (keep ? ref[i] : 0)) diff++;
                }
                errors.push(diff);
            }
            const ui = await frame();
            function sample(x,y) { return ui[(y*w+x)*scale] & 0xffffff; }
            const colors = [sample(100,90),sample(101,90),sample(140,120),sample(101,150),
                sample(240,150),sample(370,100)];
            const scene = await frame();
            const samples = points => points.map(([x,y]) => scene[(y*w+x)*scale] & 0xffffff);
            const outlines = samples([[30,10],[100,10],[170,30],[230,50],[290,30],[355,20],
                [350,40],[420,30],[20,90],[90,110],[150,90]]);
            const holes = samples([[30,30],[100,30],[230,30],[30,110],[420,10],[10,10]]);
            const images = samples([[210,90],[280,100],[300,80],[340,80],[360,100],[380,80],
                [240,280],[310,280]]);
            const clips = samples([[29,155],[30,149],[30,150],[69,189],[70,160],[50,190],
                [100,210],[100,170],[140,155],[115,235],[135,235]]);
            const arcs = samples([[217,190],[217,210],[310,210],[290,210],[290,190],[310,190],
                [400,185],[415,200],[421,179],[421,221]]);
            let error=0, count=0;
            for (let y=2*scale;y<28*scale;y++) for (let x=2*scale;x<28*scale;x++) {
                if (x*x+y*y>=(28*scale)**2) continue;
                const red=scene[(200*scale-y-1)*w+200*scale+x]&255;
                error+=Math.abs(red-128);
                count++;
            }
            return {errors,colors,ink,outlines,holes,images,clips,arcs,sectorError:error/count};
        }, {data,scale,mode});
        console.log(mode,scale,result);
        assert.deepEqual(result.errors,[0,0,0,0]);
        assert.deepEqual(result.colors,[0,mode==='discard'?0:255,0,65280,65280,16711680]);
        const white=0xffffff, blue=0xff0000, green=0xff00, tw=mode==='turbowarp';
        assert.deepEqual(result.outlines,[white,white,white,white,white,white,0,white,white,white,white]);
        assert.deepEqual(result.holes,Array(6).fill(0));
        assert.ok(result.sectorError<15, 'Transparent sector mean absolute error');
        assert.deepEqual(result.arcs.slice(1),[0,white,white,white,0,white,white,white,0]);
        assert.ok([0xfe00ff,0xff00ff,0xff00fe].includes(result.images[0]), 'Custom pen color');
        assert.deepEqual(result.images.slice(1),[green,blue,tw?255:0,tw?green:0,tw?blue:0,tw?green:0,blue]);
        assert.deepEqual(result.clips,[0,0,tw?blue:0,tw?blue:0,0,0,white,tw?white:0,0,tw?white:0,0]);
    } finally {
        await page.close();
    }
}
(async () => {
    const browser = await chromium.launch({channel:process.env.CHANNEL || 'msedge'});
    try {
        for(const scale of [1,2])
            for(const mode of ['discard','turbowarp']) await test(browser,mode,scale);
    } finally {await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1;});
