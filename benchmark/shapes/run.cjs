// Run the built SB3 with TurboWarp's compiler and read back the actual pen layer.
const fs = require('node:fs');
const {chromium} = require(process.env.PW || 'playwright-core');

async function measure(browser, path, q, bench) {
  const page = await browser.newPage({viewport:{width:q*480,height:q*360}});
  try {
    await page.setContent('<body style="margin:0"><div id="stage" style="width:100vw;height:100vh"></div></body>');
    await page.addScriptTag({path:'debugger/player/vendor/scaffolding-with-music.js'});
    const result = await page.evaluate(async ({data,bench})=>{
      const player = new Scaffolding.Scaffolding();
      player.setup();
      player.appendTo(document.getElementById('stage'));
      const {vm,renderer:r} = player, rt=vm.runtime, gl=r.gl;
      await player.loadProject(Uint8Array.from(atob(data),c=>c.charCodeAt(0)).buffer);
      await Promise.all(Object.values(r._allSkins).filter(s=>s?._svgImage&&!s._svgImageLoaded).map(s=>s._svgImage.decode()));
      for(let i=0;Object.values(r._allSkins).some(s=>s?._svgImage&&!s._svgImageLoaded);i++){
        if(i>120)throw Error("SVG loading timeout");
        await new Promise(requestAnimationFrame);
      }
      vm.setCompilerOptions({enabled:true,warpTimer:false});
      r.setUseHighQualityRender(true);
      const target=rt.targets.find(t=>!t.isStage);
      const vars=Object.values(target.variables);
      const get=name=>vars.find(v=>v.name===name)?.value;
      const run=()=>{
        vm.greenFlag();
        if(!rt.threads.some(t=>t.isCompiled))throw Error("compiler off");
        let steps=0;
        do {rt._step();if(++steps>100)throw Error("timeout");}while(rt.threads.some(t=>!t.updateMonitor));
        if(get('__scl_status')!=='done')throw Error('failed '+get('__scl_status'));
        r.draw();
      };
      let stamps=0;
      const original=r.penStamp;
      r.penStamp=function(...args){stamps++;return original.apply(this,args);};
      run();
      r.penStamp=original;
      const pen=r._allSkins[r._penSkinId], [w,h]=pen._size;
      const pixels=new Uint8Array(w*h*4);
      const samples=[];
      const sync=()=>{gl.bindFramebuffer(gl.FRAMEBUFFER,null);gl.readPixels(0,0,1,1,gl.RGBA,gl.UNSIGNED_BYTE,pixels);};
      if(bench){
        for(let i=0;i<82;i++){
          await new Promise(requestAnimationFrame);
          sync();const start=performance.now();run();sync();
          if(i>=21)samples.push(performance.now()-start);
        }
      }
      gl.bindFramebuffer(gl.FRAMEBUFFER,pen._framebuffer.framebuffer);
      gl.readPixels(0,0,w,h,gl.RGBA,gl.UNSIGNED_BYTE,pixels);
      gl.bindFramebuffer(gl.FRAMEBUFFER,null);
      if(gl.getError())throw Error('GL error');
      const canvas=document.createElement('canvas');
      canvas.width=w; canvas.height=h;
      const ctx=canvas.getContext('2d'), img=ctx.createImageData(w,h);
      for(let i=0;i<pixels.length;i+=4){
        for(let k=0;k<3;k++)img.data[i+k]=pixels[i+3]?Math.round(pixels[i+k]*255/pixels[i+3]):0;
        img.data[i+3]=pixels[i+3];
      }
      ctx.putImageData(img,0,0);
      return {stamps,zoom:get('__scl_sh_zoom'),w,h,median:samples.slice().sort((a,b)=>a-b)[30],
        samples,png:canvas.toDataURL().split(',')[1]};
    },{data:fs.readFileSync(path).toString('base64'),bench});
    const dir=path.slice(0,path.lastIndexOf('.'));
    fs.writeFileSync(dir+'-'+q+'.png',Buffer.from(result.png,'base64'));
    delete result.png;
    fs.writeFileSync(dir+'-'+q+'.json',JSON.stringify(result));
    console.log(path,q,result.stamps,result.zoom,result.median);
  } finally {await page.close();}
}

(async()=>{
  const browser=await chromium.launch({channel:process.env.CHANNEL||'msedge'});
  try {
    for(const path of process.argv.slice(2)){
      await measure(browser,path,Number(process.env.SCALE||2),!!process.env.BENCH);
    }
  } finally {await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1;});
