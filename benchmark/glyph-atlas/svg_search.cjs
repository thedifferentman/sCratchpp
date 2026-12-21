const pw=require(process.env.PW||'playwright-core'),fs=require('fs'),assert=require('node:assert/strict');
const adaptive=process.argv.includes('--adaptive');
const root=adaptive?'build/glyph-atlas/svg-adaptive/':'build/glyph-atlas/svg-search/';
(async()=>{
 const browser=await pw.chromium.launch({channel:'msedge'});
 try{
 const page=await browser.newPage({viewport:{width:960,height:720}});
 await page.setContent('<body style="margin:0"><div id="stage" style="width:960px;height:720px"></div></body>');
 await page.addScriptTag({path:'debugger/player/vendor/scaffolding-with-music.js'});
 const reuse=adaptive||process.argv.includes('--reuse');
 const widths=adaptive?[960,961,960,959,1200,480,2048,1920,481,2048,960]:reuse?[960,960,961,960,1200,960,2048,480]:process.argv.includes('--all')?Array.from({length:1569},(_,i)=>480+i):
   [480,481,482,539,630,720,800,900,959,960,961,1024,1078,1200,1264,1265,1280,1440,1536,1600,1920,2047,2048];
 const result=await page.evaluate(async({data,widths,reuse})=>{
   const player=new Scaffolding.Scaffolding();
   player.setup();player.appendTo(document.getElementById('stage'));
   const {vm,renderer:r}=player,rt=vm.runtime;
   const sb=Uint8Array.from(atob(data),c=>c.charCodeAt(0)).buffer;
   vm.setCompilerOptions({enabled:true,warpTimer:false});
   r.setUseHighQualityRender(true);
   const gl=r.gl,read=gl.readPixels,old=r.isTouchingDrawables;
   let reads=0,bits=[];
   gl.readPixels=function(...args){reads++;return read.apply(this,args)};
   r.isTouchingDrawables=function(id,...args){
     const ans=old.call(this,id,...args);
     bits.push([r._allDrawables[id].skin._largestMIPScale,+ans]);return ans
   };
   const out=[];
   for(const w of widths){
     if(!reuse||!out.length)await player.loadProject(sb.slice(0));
     await Promise.all(Object.values(r._allSkins).filter(s=>s?._svgImage&&!s._svgImageLoaded).map(s=>s._svgImage.decode()));
     r.resize(w,Math.round(w*.75));
     bits=[];reads=0;
     const start=performance.now();
     vm.greenFlag();
     if(!rt.threads.some(t=>t.isCompiled))throw Error('not compiled');
     let steps=0;
     while(rt.threads.length&&steps++<30)rt._step();
     const ms=performance.now()-start;
     const got=+rt.getTargetForStage().variables.width.value;
     out.push({w,got,bits,reads,steps,ms,glError:gl.getError()});
   }
   return out;
 },{data:fs.readFileSync(root+'project.sb3').toString('base64'),widths,reuse});
 fs.writeFileSync(root+(reuse?'reuse.json':widths.length>100?'results.json':'sample.json'),JSON.stringify(result));
 if(reuse){
   console.table(result.map(({bits,...v})=>v));
   if(adaptive){
      assert(result.slice(0,10).every(v=>v.w===v.got&&!v.reads&&!v.glError&&v.bits.length===11));
      assert(result[10].got===-1&&result[10].bits.length===0);
      return;
   }
   assert(result.every(v=>v.reads===0&&v.bits.length===11&&!v.glError));
   assert(result.slice(0,2).every(v=>v.w===v.got));
   assert(result[3].w!==result[3].got);
   return;
 }
 const bad=result.filter(x=>x.w!==x.got||x.reads||x.glError||x.bits.length!==11);
 console.log(result.length,bad.length,JSON.stringify(bad.slice(0,3)),JSON.stringify(result.slice(-1)));
 assert.equal(bad.length,0);
 }finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
