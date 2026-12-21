// Run at repo root after build.py. Use the same input sequence in both SB3s.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const {chromium} = require(process.env.PW || 'playwright-core');

async function run(browser, project, continuous) {
    const scale = Number(process.env.SCALE || 2);
    const page = await browser.newPage({viewport: {width: 480 * scale, height: 360 * scale}});
    try {
        await page.setContent('<body style="margin:0"><div id="stage" style="height:100vh"></div></body>');
        await page.addScriptTag({path: 'debugger/player/vendor/scaffolding-with-music.js'});
        const data = fs.readFileSync(project + '/build/project.sb3').toString('base64');
        const result = await page.evaluate(async ({data, scale, continuous}) => {
            const player = new Scaffolding.Scaffolding();
            player.setup();
            player.appendTo(document.querySelector('#stage'));
            const {vm, renderer: r} = player, rt = vm.runtime, gl = r.gl;
            await player.loadProject(Uint8Array.from(atob(data), c => c.charCodeAt(0)).buffer);
            vm.setCompilerOptions({enabled: true, warpTimer: false});
            r.setUseHighQualityRender(scale > 1);
            const sprite = rt.targets.find(t => !t.isStage);
            const vars = Object.values(sprite.variables);
            const get = name => vars.find(v => v.name === name)?.value;
            const original = r.penStamp;
            let stamps = 0;
            r.penStamp = function (...args) {
                stamps++;
                return original.apply(this, args);
            };
            vm.greenFlag();
            if (!rt.threads.some(t => t.isCompiled)) throw Error('TurboWarp compiler disabled');
            const pixel = new Uint8Array(4);
            function sync() {
                gl.bindFramebuffer(gl.FRAMEBUFFER, null);
                gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixel);
            }
            async function frame(x, y, isDown = false) {
                await new Promise(requestAnimationFrame);
                vm.postIOData('mouse', {x, y, canvasWidth: 480, canvasHeight: 360, isDown});
                sync();
                const t = performance.now();
                rt._step();
                sync();
                const ms = performance.now() - t;
                if (get('__scl_status') !== 'running' || !rt.threads.some(t => t.isCompiled))
                    throw Error('Unexpected VM state ' + get('__scl_status'));
                return ms;
            }
            const images = {};
            function capture(name, probes) {
                const pen = r._allSkins[r._penSkinId], [w,h] = pen._size;
                const bytes = new Uint8Array(w*h*4);
                gl.bindFramebuffer(gl.FRAMEBUFFER, pen._framebuffer.framebuffer);
                gl.readPixels(0, 0, w, h, gl.RGBA, gl.UNSIGNED_BYTE, bytes);
                gl.bindFramebuffer(gl.FRAMEBUFFER, null);
                if (gl.getError() || w !== 480 * scale || h !== 360 * scale)
                    throw Error('Unexpected framebuffer ' + w + 'x' + h);
                for (const [x, y, rgb] of probes) {
                    const at = (y*w+x)*scale*4;
                    const actual = (bytes[at]<<16) | (bytes[at+1]<<8) | bytes[at+2];
                    // Scratch pen HSV conversion may round a channel by one.
                    const error = [0,8,16].map(n => Math.abs(((actual>>n)&255) - ((rgb>>n)&255)));
                    if (Math.max(...error) > 2 || bytes[at+3] !== 255)
                        throw Error(name + ' pixel ' + [x,y] + ' expected ' + rgb.toString(16) +
                            ' got ' + actual.toString(16));
                }
                const canvas = document.createElement('canvas');
                canvas.width = w;
                canvas.height = h;
                canvas.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray(bytes.buffer),w,h),0,0);
                images[name] = canvas.toDataURL().split(',')[1];
            }
            await frame(12,12);
            if (get('__scl_sh_zoom') != scale || stamps < 20) throw Error('Missing text or failed calibration');
            capture('initial', [[240,76,0x352437], [280,143,0xffebad], [32,313,0xffbd60]]);
            await frame(32,313,true);
            await frame(32,313);
            capture('unchecked', [[240,76,0x091126], [32,313,0x425779]]);
            await frame(246,256,true);
            await frame(405,256,true);
            await frame(405,256);
            capture('dragged', [[240,143,0xffebad], [330,143,0x111b33]]);
            await frame(390,313,true);
            await frame(390,313);
            capture('centered', [[280,143,0x111b33], [330,143,0x091126], [286,256,0xf3f6ff]]);
            await frame(32,313,true);
            await frame(32,313);
            await frame(286,256,true);
            const drag = [], idle = [];
            for (let i=0; i<63; i++) {
                const ms = await frame(i % 2 ? 206 : 366,256,true);
                if (i >= 22) drag.push(ms);
            }
            await frame(366,256);
            const before = stamps;
            for (let i=0; i<41; i++) idle.push(await frame(366,256));
            if ((stamps > before) !== continuous) throw Error('Incorrect idle redraw behavior');
            capture('final', [[240,76,0x352437], [240,143,0xffebad]]);
            const median = values => [...values].sort((a,b) => a-b)[20];
            return {images, drag: median(drag), idle: median(idle), samples: {drag,idle}};
        }, {data, scale, continuous});
        const {images, ...stats} = result;
        const dir = project + '/build/' + (scale === 1 ? '1x-' : '');
        for (const [name, png] of Object.entries(images))
            fs.writeFileSync(dir + name + '.png', Buffer.from(png, 'base64'));
        fs.writeFileSync(dir + 'timings.json', JSON.stringify(stats));
        console.log(project, 'drag', stats.drag.toFixed(2), 'idle', stats.idle.toFixed(2), 'ms');
        return result;
    } finally {
        await page.close();
    }
}

(async () => {
    const browser = await chromium.launch({channel: process.env.CHANNEL || 'msedge'});
    try {
        const base = await run(browser, 'build/nuklear-continuous', true);
        const demo = await run(browser, 'examples/nuklear', false);
        for (const name of Object.keys(base.images))
            assert.ok(base.images[name] === demo.images[name], name + ' image mismatch');
        assert.ok(demo.drag <= 1.5 * base.drag && demo.idle <= 1.5 * base.idle, 'Performance regression');
        console.log('Five matching frames. Input, redraw and timing checks passed.');
    } finally {
        await browser.close();
    }
})().catch(err => {console.error(err); process.exitCode = 1;});
