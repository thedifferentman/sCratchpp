const pw = require(process.env.PW || 'playwright-core');
const fs = require('fs');
const joins = process.argv[2] === '--joins';
const bezier = process.argv[2] === '--bezier';
const rounded = process.argv[2] === '--rounded';
const ellipse = process.argv[2] === '--ellipse';
const rect = process.argv[2] === '--rect';
const root = joins ? 'build/bezier-joins/' : bezier ? 'build/bezier/' : rounded ? 'build/roundrect-stamp/' : ellipse ? 'build/ellipse-stamp/' : rect ? 'build/rect-stamp/' : 'build/stamp/';
const scale = Number(process.env.SCALE || 2);
const output = root + scale + 'x/';
fs.mkdirSync(output,{recursive:true});
(async()=>{
 const browser=await pw.chromium.launch({channel:'msedge',args:['--enable-unsafe-swiftshader']});
 try{
 const ids=process.argv.slice(rect || ellipse || rounded || bezier || joins ? 3 : 2);
 if(joins && !ids.length)for(const w of [2,6])for(const m of ['pen','flat','trap','fused','fast'])ids.push(m+'-'+w,m+'-'+w+'-x8');
 if(bezier && !ids.length)for(const method of ['dc','fd','dcgeom','fdgeom'])ids.push(method+'-255',method+'-255-x8',method+'-128');
 if(rounded && !ids.length)for(const alpha of [128,255])for(const method of ['caps','four','frame','scan'])ids.push(method+'-'+alpha,method+'-'+alpha+'-x8');
 if(ellipse && !ids.length)ids.push('e64-128','e64-128-x8','e128-128','e128-128-x8','e208-128','e208-128-x8','e208-255');
 if(rect && !ids.length)for(const alpha of [128,255])for(const method of ['binary','greedy','frame','triangle','scan']){
   ids.push(method+'-'+alpha,method+'-'+alpha+'-x8');
 }
 if(!ids.length)for(const alpha of [128,255,64,192]){
   for(const method of ['pen','stamp','adaptive']){
      ids.push(method+'-'+alpha);
      if(alpha===128||alpha===255)ids.push(method+'-'+alpha+'-x16');
   }
 }
 for(const id of ids){
 const p=await browser.newPage({viewport:{width:480*scale,height:360*scale}});
 p.on('pageerror',e=>console.error(e)); p.on('console',m=>{if(m.type()==='error')console.log(m.text().slice(0,200))});
 await p.setContent('<body style="margin:0"><div id="stage" style="width:100vw;height:100vh"></div></body>');
 await p.addScriptTag({path:'debugger/player/vendor/scaffolding-with-music.js'});
 await p.evaluate(async data=>{
  window.player=new Scaffolding.Scaffolding();
  player.setup();player.appendTo(document.getElementById('stage'));
  const vm=player.vm;vm.setCompilerOptions({enabled:true,warpTimer:false});
  await player.loadProject(Uint8Array.from(atob(data),x=>x.charCodeAt(0)).buffer);
  vm.setCompilerOptions({enabled:true,warpTimer:false});vm.setRuntimeOptions({miscLimits:false,fencing:false});
  player.renderer.setUseHighQualityRender(true);
  vm.start();
 },fs.readFileSync(root+id+'/build/project.sb3').toString('base64'));
 await p.waitForTimeout(450);
 const report=await p.evaluate(()=>{
    const {vm,renderer}=player,rt=vm.runtime,gl=renderer.gl;
    const target=rt.targets.find(t=>!t.isStage);
    const stats={hq:renderer.useHighQualityRender,gl:gl.getParameter(gl.getExtension('WEBGL_debug_renderer_info').UNMASKED_RENDERER_WEBGL)};
    window.run=()=>{
        vm.greenFlag();
        if(!rt.threads.some(t=>t.isCompiled))throw Error('compiler disabled');
        let steps=0;
        do{rt._step();if(++steps>5000)throw Error('timeout')}while(rt.threads.some(t=>!t.updateMonitor));
        if(Object.values(target.variables).find(v=>v.name==='__scl_status').value!=='done')throw Error('project failed');
    };
    let stamps=0;
    const stamp=renderer.penStamp;
    renderer.penStamp=function(...args){stamps++;return stamp.apply(this,args)};
    run();renderer.draw();
    renderer.penStamp=stamp;
    stats.stamps=stamps;
    return {...stats,size:target.size,costume:target.currentCostume,alpha:target.effects.ghost}
 });
 console.log(id,report);
 fs.writeFileSync(output+id+'.info.json', JSON.stringify(report));
 if(id.includes('-x')){
    const timed=await p.evaluate(async()=>{
       const gl=player.renderer.gl, buf=new Uint8Array(4);
       const sync=()=>{gl.bindFramebuffer(gl.FRAMEBUFFER,null);gl.readPixels(0,0,1,1,gl.RGBA,gl.UNSIGNED_BYTE,buf)};
       const samples=[];
       for(let i=0;i<32;i++){
          await new Promise(requestAnimationFrame);
          sync();
          const start=performance.now();
          run();
          player.renderer.draw();
          const submit=performance.now();
          sync();
          const stop=performance.now();
          if(i>=11)samples.push([submit-start,stop-start]);
       }
       const median=j=>samples.map(s=>s[j]).sort((a,b)=>a-b)[10];
       return {cpu:median(0),total:median(1),samples};
    });
    console.log(id,timed.cpu,timed.total);
    fs.writeFileSync(output+id+'.json',JSON.stringify(timed));
 } else {
 await p.waitForTimeout(200);
 await p.screenshot({path:output+id+'.png'});
 }
 await p.close();
 }
 }finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
