const pw = require(process.env.PW || 'playwright-core');
const fs = require('fs');
const root='build/image-stamp/';
const cases=JSON.parse(fs.readFileSync(root+(process.env.CASE_FILE||'cases.json')));
async function probe(browser,method,scale,sw) {
    const out=root+(sw?'sw':'gpu')+'-'+scale+'/';
    fs.mkdirSync(out,{recursive:true});
    const width=480*scale,height=360*scale;
    const page=await browser.newPage({viewport:{width,height}});
    try {
        await page.setContent('<body style="margin:0"><div id="stage" style="width:100vw;height:100vh"></div></body>');
        await page.addScriptTag({path:'debugger/player/vendor/scaffolding-with-music.js'});
        const result=await page.evaluate(async ({data,method,sizes,scale,bench,sweep})=>{
            const player=new Scaffolding.Scaffolding();
            player.setup();
            player.appendTo(document.getElementById('stage'));
            const {vm,renderer:r}=player,rt=vm.runtime,gl=r.gl;
            await player.loadProject(Uint8Array.from(atob(data),x=>x.charCodeAt(0)).buffer);
            vm.setCompilerOptions({enabled:true,warpTimer:false});
            r.setUseHighQualityRender(true);
            const t=rt.targets.find(t=>!t.isStage);
            const params=Object.values(t.variables).find(v=>v.name==='stretch::params').value;
            let pen;
            const pixel=new Uint8Array(4);
            const sync=()=>{gl.bindFramebuffer(gl.FRAMEBUFFER,null);gl.readPixels(0,0,1,1,gl.RGBA,gl.UNSIGNED_BYTE,pixel);};
            const run=(w,h,n=1,x=0,y=0)=>{
                [w,h,scale,n,x,y].forEach((v,i)=>params[i]=v);
                const start=performance.now();
                vm.greenFlag();
                if(!rt.threads.some(t=>t.isCompiled))throw Error('compiler off');
                let steps=0;
                do {rt._step();if(++steps>100)throw Error('timeout');}while(rt.threads.some(t=>!t.updateMonitor));
                r.draw();sync();
                return performance.now()-start;
            };
            const shots=[];
            const stamp=r.penStamp;
            let count=0;
            r.penStamp=function(...args){count++;return stamp.apply(this,args)};
            for(const [w,h] of sizes){
                count=0;
                run(w,h,1,w%2===1?.5:0,h%2===1?-.5:0);
                pen=r._allSkins[r._penSkinId]; const [width,height]=pen._size;
                const pixels=new Uint8Array(width*height*4);
                gl.bindFramebuffer(gl.FRAMEBUFFER,pen._framebuffer.framebuffer);
                gl.readPixels(0,0,width,height,gl.RGBA,gl.UNSIGNED_BYTE,pixels);
                gl.bindFramebuffer(gl.FRAMEBUFFER,null);
                let raw='',strays=0;
                for(let y=0;y<height;y++){
                    const j=y-height/2;
                    for(let x=0;x<width;x++){
                        const i=x-width/2;
                        if((Math.abs(i+.5)>180||Math.abs(j+.5)>120)&&pixels[(y*width+x)*4+3])strays++;
                    }
                    if(j>=-120&&j<120){
                        const start=(y*width+width/2-180)*4;
                        raw+=String.fromCharCode(...pixels.subarray(start,start+1440));
                    }
                }
                shots.push({w,h,count,strays,data:btoa(raw)});
            }
            r.penStamp=stamp;
            const widths=[];
            if(sweep){
                const src=Uint8Array.from(atob(sweep),x=>x.charCodeAt(0));
                const pixels=new Uint8Array(264*68*4);
                const [width,height]=pen._size;
                for(let w=32;w<=256;w++){
                    run(w,64,1,(w%2)/2,0);
                    gl.bindFramebuffer(gl.FRAMEBUFFER,pen._framebuffer.framebuffer);
                    gl.readPixels(width/2-132,height/2-34,264,68,gl.RGBA,gl.UNSIGNED_BYTE,pixels);
                    gl.bindFramebuffer(gl.FRAMEBUFFER,null);
                    let errors=0,alpha=0;
                    for(let i=0;i<68;i++)for(let j=0;j<264;j++){
                        const x=j-132+Math.floor(w/2), y=i-2;
                        const u=Math.floor((x+.5)*64/w);
                        const a=(i*264+j)*4, b=(y*64+u)*4;
                        const opacity=(x>=0&&x<w&&y>=0&&y<64)?src[b+3]:0;
                        if(pixels[a+3]!==opacity){errors++;alpha++;continue;}
                        if(!opacity)continue;
                        for(let k=0;k<3;k++)if(Math.abs(pixels[a+k]-src[b+k]*opacity/255)>1.5){errors++;break;}
                    }
                    if(errors)widths.push([w,errors,alpha]);
                }
            }
            const runs=[];
            if(bench){
                for(let i=0;i<38;i++){
                    await new Promise(requestAnimationFrame);
                    sync();
                    const time=run(160,80,16);
                    if(i>=7)runs.push(time);
                }
            }
            if(gl.getError()||pen.renderQuality!==scale)throw Error('quality or WebGL error '+pen.renderQuality);
            return {gpu:gl.getParameter(gl.getExtension('WEBGL_debug_renderer_info').UNMASKED_RENDERER_WEBGL),shots,widths,maxViewport:[...gl.getParameter(gl.MAX_VIEWPORT_DIMS)],
                median:runs.slice().sort((a,b)=>a-b)[15],runs};
        },{data:fs.readFileSync(root+method+'/build/project.sb3').toString('base64'),method,scale,
           sweep:scale===2&&['rows','pair','quad','single'].includes(method)?fs.readFileSync(root+'chart.bin').toString('base64'):null,
           sizes:cases[method==='mosaic'?'mosaic':'normal'],bench:!sw&&scale===2});
        result.shots.forEach((s,i)=>{
            fs.writeFileSync(out+method+'-'+i+'.bin',Buffer.from(s.data,'base64'));delete s.data;
        });
        fs.writeFileSync(out+method+'.json',JSON.stringify(result,null,2));
        console.log(out,method,result.shots.length,result.shots[0].count,result.median,result.widths.length,result.widths.slice(0,3));
    } finally {await page.close();}
}
(async()=>{
    for(const sw of [false,true]){
        const browser=await pw.chromium.launch({channel:'msedge',args:sw?['--use-angle=swiftshader','--enable-unsafe-swiftshader']:[]});
        try {
            const args=process.argv.slice(2);
            for(const scale of (args.length&&!process.env.ALL_Q?[2]:[2,1,2.5,4])) for(const method of (args.length?args:scale===2?['rows','pair','quad','single','mosaic','fish','far','preset']:['rows','pair'])){
                await probe(browser,method,scale,sw);
            }
        }finally{await browser.close();}
    }
})().catch(e=>{console.error(e);process.exitCode=1});
