const fs=require('fs');
const pw=require(process.env.PW || 'playwright-core');
const root='build/image-stamp/';
async function probe(browser,method,sw,q) {
    const p=await browser.newPage({viewport:{width:480*q,height:360*q}});
    try {
        await p.setContent('<body style="margin:0"><div id="stage" style="width:100vw;height:100vh"></div></body>');
        await p.addScriptTag({path:'debugger/player/vendor/scaffolding-with-music.js'});
        const r=await p.evaluate(async ({q,src,project,method,sw})=>{
            const decode=s=>Uint8Array.from(atob(s),x=>x.charCodeAt(0));
            const chart=decode(src),player=new Scaffolding.Scaffolding();
            player.setup();player.appendTo(document.getElementById('stage'));
            const {vm,renderer:r}=player,rt=vm.runtime,gl=r.gl;
            const t0=performance.now();
            await player.loadProject(decode(project).buffer);
            const load=performance.now()-t0;
            vm.setCompilerOptions({enabled:true,warpTimer:false});
            r.setUseHighQualityRender(true);
            const t=rt.targets.find(t=>!t.isStage);
            const vars=Object.values(t.variables);
            const params=vars.find(v=>v.name==='stretch::params').value;
            const status=vars.find(v=>v.name==='__scl_status');
            const run=(w,h,x,y,n)=>{
                [w,h,q,n,x,y].forEach((v,i)=>params[i]=v);
                vm.greenFlag();
                if(!rt.threads.some(t=>t.isCompiled))throw Error('compiler disabled');
                let steps=0;
                do {rt._step();if(++steps>100)throw Error('timeout');}while(rt.threads.some(t=>!t.updateMonitor));
                if(status.value!=='done')throw Error('run failed');
            };
            const stamp=r.penStamp;
            let stamps=0;
            r.penStamp=function(...args){stamps++;return stamp.apply(this,args);};
            run(160,80,0,0,1);
            const first=stamps;
            r.penStamp=stamp;
            const pen=r._allSkins[r._penSkinId];
            if(pen.renderQuality!==q)throw Error('wrong pen ratio');
            const side=264,center=132;
            const pixels=new Uint8Array(side*side*4);
            const failed=[];
            let total=0,wrong=0,alpha=0,maximum=0;
            const check=(w,h,dx,dy)=>{
                run(w,h,dx+w%2/2,-dy-h%2/2,1);
                gl.bindFramebuffer(gl.FRAMEBUFFER,pen._framebuffer.framebuffer);
                gl.readPixels(pen._size[0]/2+dx-center,pen._size[1]/2+dy-center,side,side,gl.RGBA,gl.UNSIGNED_BYTE,pixels);
                gl.bindFramebuffer(gl.FRAMEBUFFER,null);
                let errors=0;
                for(let j=0;j<side;j++)for(let i=0;i<side;i++){
                    const x=i-center+Math.floor(w/2),y=j-center+Math.floor(h/2);
                    const u=Math.floor((x+.5)*64/w),v=Math.floor((y+.5)*64/h);
                    const a=(j*side+i)*4,b=(v*64+u)*4;
                    const expected=x>=0&&x<w&&y>=0&&y<h?chart[b+3]:0;
                    if(pixels[a+3]!==expected){errors++;alpha++;continue;}
                    if(!expected)continue;
                    for(let k=0;k<3;k++)if(Math.abs(pixels[a+k]-chart[b+k]*expected/255)>1.5){errors++;break;}
                }
                if(errors)failed.push([w,h,dx,dy,errors]);
                total++;wrong+=errors;maximum=Math.max(maximum,errors);
            };
            const step=Number(method.slice(4));
            if(step){
                for(let w=32;w<=256;w+=step)for(let h=32;h<=256;h+=step)check(w,h,0,0);
            }else{
                for(let i=0;i<225;i++)check(32+i,32+(i*83+7)%225,0,0);
            }
            const sweep=total;
            for(const [dx,dy] of [[91,32],[-88,-37]])for(const [w,h] of [[32,32],[160,80],[256,256],[128,192]])check(w,h,dx,dy);
            const runs=[],pixel=new Uint8Array(4);
            const sync=()=>{gl.bindFramebuffer(gl.FRAMEBUFFER,null);gl.readPixels(0,0,1,1,gl.RGBA,gl.UNSIGNED_BYTE,pixel);};
            if(!sw&&q===2)for(let i=0;i<38;i++){
                await new Promise(requestAnimationFrame);
                sync();
                const start=performance.now();
                run(160,80,0,0,16);r.draw();sync();
                if(i>=7)runs.push(performance.now()-start);
            }
            if(gl.getError())throw Error('GL error');
            return {load,method,sw,q,first,sweep,total,wrong,maximum,alpha,failed,runs,median:runs.slice().sort((a,b)=>a-b)[15]};
        },{method,sw,q,src:fs.readFileSync(root+'chart.bin').toString('base64'),project:fs.readFileSync(root+method+'/build/project.sb3').toString('base64')});
        fs.writeFileSync(root+method+'/'+(sw?'sw':'gpu')+q+'.json',JSON.stringify(r,null,2));
        console.log(method,sw,q,r.total,r.wrong,r.failed.length,r.failed.slice(0,4),r.first,r.median);
        if(r.wrong)process.exitCode=1;
    } finally {await p.close();}
}
(async()=>{
    for(const sw of [false,true]){
        const browser=await pw.chromium.launch({channel:'msedge',args:sw?['--use-angle=swiftshader','--enable-unsafe-swiftshader']:[]});
        try {
            for(const method of process.argv.slice(2))for(const q of (process.env.ALL_Q?[2,1,2.5,4]:[2]))await probe(browser,method,sw,q);
        }finally{await browser.close();}
    }
})().catch(e=>{console.error(e);process.exitCode=1});
