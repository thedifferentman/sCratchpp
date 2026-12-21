const pw = require(process.env.PW || 'playwright-core');
const fs = require('fs');
const root = 'build/glyph-atlas/';

async function sweep(browser, side) {
    const page = await browser.newPage({viewport:{width:960,height:720}});
    try {
        await page.setContent('<body style="margin:0"><div id="stage" style="width:960px;height:720px"></div></body>');
        await page.addScriptTag({path:'debugger/player/vendor/scaffolding-with-music.js'});
        const result = await page.evaluate(async ({data,raw})=>{
            const decode = x=>Uint8Array.from(atob(x),c=>c.charCodeAt(0));
            const mask = decode(raw), capacity = mask.length/324;
            const player = new Scaffolding.Scaffolding();
            player.setup();
            player.appendTo(document.getElementById('stage'));
            const {vm,renderer:r} = player, rt = vm.runtime, gl = r.gl;
            await player.loadProject(decode(data).buffer);
            vm.setCompilerOptions({enabled:true,warpTimer:false});
            r.setUseHighQualityRender(true);
            const t = rt.targets.find(t=>!t.isStage);
            const params = Object.values(t.variables).find(v=>v.name==='print::params').value;
            const pixels = new Uint8Array(960*720*4);
            const count = Math.min(960,capacity);
            const bad = [];
            let cases=0, wrong=0, glyphs=0;
            // Probe zoom steps on the same compiled drawing loop. Keep the
            // bias away from exact ties at nearest-neighbour discontinuities.
            for(let n=160;n<=200;n++){
                const p=n/10;
                let bias=0, best=0;
                for(let j=0;j<=100;j++){
                    const b=j/1000;
                    let dist=.5;
                    for(let k=-9;k<=9;k++){
                        const x=k*p/18-.5-b;
                        dist=Math.min(dist,Math.abs(x-Math.round(x)));
                    }
                    if(dist>best+1e-9){best=dist;bias=b;}
                }
                const ix = Array.from({length:24},(_,i)=>Math.floor((i-12+.5+bias)*18/p)+9);
                for(let j=0;j<capacity;j+=count){
                    const start=Math.min(j,capacity-count);
                    params[0]=p;
                    params[1]=bias;
                    params[2]=4+2*start;
                    vm.greenFlag();
                    if (!rt.threads.some(t=>t.isCompiled))throw Error('Compiler disabled');
                    let ticks=0;
                    do {rt._step();if(++ticks>50)throw Error('Timeout');} while(rt.threads.some(t=>!t.updateMonitor));
                    r.draw();
                    gl.bindFramebuffer(gl.FRAMEBUFFER,null);
                    gl.readPixels(0,0,960,720,gl.RGBA,gl.UNSIGNED_BYTE,pixels);
                    if(gl.getError())throw Error('Readback failed');
                    cases++;
                    let errors=0,first;
                    for(let a=j-start;a<count;a++){
                        glyphs++;
                        const offset=(start+a)*324;
                        const x=a%40*24, y=72+Math.floor(a/40)*24;
                        for(let row=0;row<24;row++){
                            const v=ix[row];
                            for(let col=0;col<24;col++){
                                const u=ix[col];
                                const alpha = u>=0&&v>=0&&u<18&&v<18?mask[offset+v*18+u]:0;
                                const real=255-pixels[((719-y-row)*960+x+col)*4];
                                if(Math.abs(real-alpha*237/255)>1.5){
                                    if(!errors)first=[start+a,u,v,alpha,real];
                                    errors++;
                                }
                            }
                        }
                    }
                    if(errors)bad.push({p,bias,start,errors,first});
                    wrong+=errors;
                }
            }
            return {gpu:gl.getParameter(gl.getExtension('WEBGL_debug_renderer_info').UNMASKED_RENDERER_WEBGL),cases,glyphs,wrong,bad};
        },{data:fs.readFileSync(root+'polar-'+side+'-20/build/project.sb3').toString('base64'),
           raw:fs.readFileSync(root+'polar/'+side+'.bin').toString('base64')});
        console.log(side,result.gpu,result.cases,result.glyphs,result.wrong,result.bad.slice(0,4));
        if(result.wrong)process.exitCode=1;
        return result;
    } finally {await page.close();}
}

(async()=>{
    for(const sw of [false,true]){
        const browser=await pw.chromium.launch({channel:'msedge',args:sw?['--use-angle=swiftshader','--enable-unsafe-swiftshader']:[]});
        try{
            for(const side of [2048,4096]){
                const result=await sweep(browser,side);
                fs.writeFileSync(root+'polar/'+side+(sw?'-sw':'-gpu')+'.json',JSON.stringify(result,null,2));
            }
        }finally{await browser.close();}
    }
})().catch(e=>{console.error(e);process.exitCode=1});
