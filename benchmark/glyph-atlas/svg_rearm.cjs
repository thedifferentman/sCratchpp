const pw=require(process.env.PW||'playwright-core'),fs=require('fs'),assert=require('node:assert/strict');
const root='build/glyph-atlas/svg-rearm/';
(async()=>{
 const browser=await pw.chromium.launch({channel:'msedge'});
 try{
 const page=await browser.newPage({viewport:{width:960,height:720}});
 await page.setContent('<body style="margin:0"><div id="stage" style="width:960px;height:720px"></div></body>');
 await page.addScriptTag({path:'debugger/player/vendor/scaffolding-with-music.js'});
 const result=await page.evaluate(async data=>{
   const player=new Scaffolding.Scaffolding();
   player.setup();player.appendTo(document.getElementById('stage'));
   const {vm,renderer:r}=player,rt=vm.runtime;
   await player.loadProject(Uint8Array.from(atob(data),c=>c.charCodeAt(0)).buffer);
   await Promise.all(Object.values(r._allSkins).filter(s=>s?._svgImage&&!s._svgImageLoaded).map(s=>s._svgImage.decode()));
   vm.setCompilerOptions({enabled:true,warpTimer:false});
   r.setUseHighQualityRender(true);
   const edge=rt.targets.find(t=>t.getName()==='Edge');
   const skin=r._allDrawables[edge.drawableID].skin;
   const gl=r.gl,read=gl.readPixels,reset=skin.resetMIPs,old=r.isTouchingDrawables;
   let reads=0,resets=0,same=true,calls=0;
   gl.readPixels=function(...args){reads++;return read.apply(this,args)};
   skin.resetMIPs=function(...args){resets++;return reset.apply(this,args)};
   r.isTouchingDrawables=function(id,...args){same&&=r._allDrawables[id].skin===skin;calls++;return old.call(this,id,...args)};
   const out=[];
   function step(){
     if(!rt.threads.some(t=>t.isCompiled))throw Error('not compiled');
     for(let i=0;i<10&&rt.threads.length;i++)rt._step();
   }
   for(let i=0;i<11;i++){
     if(i){rt.startHats('event_whenkeypressed',{KEY_OPTION:'space'});step()}
     for(const w of [960,961,960]){
       r.resize(w,Math.round(w*.75));
       vm.greenFlag();step();
       const vars=Object.fromEntries(Object.values(rt.getTargetForStage().variables).map(v=>[v.name,v.value]));
       out.push({w,...vars,mip:skin._largestMIPScale,calls,reads,resets,same,clones:edge.sprite.clones.length-1});
     }
   }
   return out;
 },fs.readFileSync(root+'project.sb3').toString('base64'));
 console.table(result.filter((_,i)=>i<6||i>=27));
 fs.writeFileSync(root+'results.json',JSON.stringify(result));
 assert(result.every((v,i)=>v.count===i+1&&v.same&&v.calls===2*(i+1)&&v.clones===0&&v.hit===v.copyHit&&!v.reads&&!v.resets));
 for(let i=0;i<10;i++)assert.deepEqual(result.slice(i*3,i*3+3).map(v=>v.hit),[true,false,false]);
 }finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
