const fs = require('fs');
const pw = require(process.env.PW || 'playwright-core');
const root='build/stamp/seams/';
const scenes=JSON.parse(fs.readFileSync(root+'scenes.json'));
const list=(key,def)=>(process.env[key]||def).split(',').map(Number);
const sw=!!process.env.SW;

async function probe(browser,mode,q) {
 const page=await browser.newPage({viewport:{width:480*q,height:360*q}});
 const dir=root+'results/'+(sw?'sw':'gpu')+q+'/';
 fs.mkdirSync(dir,{recursive:true});
 try {
  await page.setContent('<body style="margin:0"><div id="stage" style="width:100vw;height:100vh"></div></body>');
  await page.addScriptTag({path:'debugger/player/vendor/scaffolding-with-music.js'});
  const report=await page.evaluate(async({data,scenes,mode,q,alphas,bench})=>{
    const player=new Scaffolding.Scaffolding();
    player.setup();player.appendTo(document.getElementById('stage'));
    const {vm,renderer:r}=player,rt=vm.runtime,gl=r.gl;
    await player.loadProject(Uint8Array.from(atob(data),c=>c.charCodeAt(0)).buffer);
    await Promise.all(Object.values(r._allSkins).filter(s=>s?._svgImage&&!s._svgImageLoaded).map(s=>s._svgImage.decode()));
    for(let tries=0;Object.values(r._allSkins).some(s=>s?._svgImage&&!s._svgImageLoaded);tries++){ if(tries>120)throw Error("SVG not loaded");await new Promise(requestAnimationFrame); }
    vm.setCompilerOptions({enabled:true,warpTimer:false});r.setUseHighQualityRender(true);
    const tgt=rt.targets.find(t=>!t.isStage); const vars=Object.values(tgt.variables);
    const params=vars.find(v=>v.name==='seam::params').value;
    const status=vars.find(v=>v.name==='__scl_status');
    const input=(a,scene,n)=>{params.splice(0,params.length,a,q,n,scene.length,...scene.flat());};
    const run=()=>{
        vm.greenFlag();
        if(!rt.threads.some(t=>t.isCompiled))throw Error('compiler off');
        let steps=0;
        do{rt._step();if(++steps>100)throw Error('timeout');}while(rt.threads.some(t=>!t.updateMonitor));
        if(status.value!=='done')throw Error('failed');
        r.draw();
    };
    let count=0;
    const stamp=r.penStamp;
    r.penStamp=function(...args){count++;return stamp.apply(this,args);};
    input(128,scenes[0],1);run();
    r.penStamp=stamp;
    const pen=r._allSkins[r._penSkinId],[w,h]=pen._size;
    if(pen.renderQuality!==q||!count)throw Error('Bad stamp setup '+count);
    const pixels=new Uint8Array(w*h*4);
    const canvas=document.createElement('canvas');
    canvas.width=w;canvas.height=h;
    const ctx=canvas.getContext('2d'),img=ctx.createImageData(w,h);
    const shots=[];
    for(const a of alphas){
        for(const [i,scene] of scenes.entries()){
            input(a,scene,1);run();
            gl.bindFramebuffer(gl.FRAMEBUFFER,pen._framebuffer.framebuffer);
            gl.readPixels(0,0,w,h,gl.RGBA,gl.UNSIGNED_BYTE,pixels);
            gl.bindFramebuffer(gl.FRAMEBUFFER,null);
            if(!pixels.some(v=>v))throw Error("Empty output "+JSON.stringify([tgt.x,tgt.y,tgt.size,tgt.effects.ghost,pen._size,Object.values(r._allSkins).map(s=>s?._svgImageLoaded)]));
            if(bench&&a===128){
                for(let j=0;j<pixels.length;j+=4){
                    for(let k=0;k<3;k++)img.data[j+k]=pixels[j+k]+255-pixels[j+3];
                    img.data[j+3]=255;
                }
                ctx.putImageData(img,0,0);
                shots.push({id:mode+'-color-'+i,raw:canvas.toDataURL().split(',')[1]});
            }
            for(let j=0;j<pixels.length;j+=4){
                img.data[j]=img.data[j+1]=img.data[j+2]=pixels[j+3];
                img.data[j+3]=255;
            }
            ctx.putImageData(img,0,0);
            shots.push({id:[mode,a,i].join('_'),raw:canvas.toDataURL().split(',')[1]});
        }
    }
    const samples=[];
    if(bench){
        input(128,scenes[0],16);
        const sync=()=>{gl.bindFramebuffer(gl.FRAMEBUFFER,null);gl.readPixels(0,0,1,1,gl.RGBA,gl.UNSIGNED_BYTE,pixels);};
        for(let j=0;j<32;j++){
            await new Promise(requestAnimationFrame);
            sync();const start=performance.now();run();sync();
            if(j>=11)samples.push(performance.now()-start);
        }
    }
    if(gl.getError())throw Error('GL error');
    const gpu=gl.getParameter(gl.getExtension('WEBGL_debug_renderer_info').UNMASKED_RENDERER_WEBGL);
    return {shots,count,gpu,median:samples.slice().sort((a,b)=>a-b)[10],samples};
  },{data:fs.readFileSync(root+mode+'/build/project.sb3').toString('base64'),mode,q,scenes,
     alphas:list('ALPHAS','64,128,192,255'),bench:q===2&&!sw});
  for(const {id,raw} of report.shots)fs.writeFileSync(dir+id+'.png',Buffer.from(raw,'base64'));
  delete report.shots;
  fs.writeFileSync(dir+mode+'.json',JSON.stringify(report));
  console.log(dir,mode,report.count,report.median);
 }finally{await page.close();}
}
(async()=>{
 const browser=await pw.chromium.launch({channel:'msedge',args:sw?['--use-angle=swiftshader','--enable-unsafe-swiftshader']:[]});
 try {for(const q of list('SCALE','2'))for(const mode of (process.argv.length>2?process.argv.slice(2):['orig','legs']))await probe(browser,mode,q);}
 finally{await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1});
