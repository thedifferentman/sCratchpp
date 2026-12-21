const pw=require(process.env.PW||'playwright-core'), fs=require('fs');
const root='build/glyph-atlas/';
(async()=>{
const browser=await pw.chromium.launch({channel:'msedge'});
try{
const page=await browser.newPage({viewport:{width:960,height:720}});
page.on('pageerror',e=>console.error(e.message));
await page.setContent('<body style="margin:0"><div id="stage" style="width:100vw;height:100vh"></div></body>');
await page.addScriptTag({path:'debugger/player/vendor/scaffolding-with-music.js'});
const id=process.env.DEMO?'cal-show':'cal-only';
const widths=process.argv.slice(2).map(Number);
if(!widths.length)for(let i=480;i<=2048;i++)widths.push(i);
const results=await page.evaluate(async({data,widths,demo})=>{
const player=new Scaffolding.Scaffolding();
player.setup();player.appendTo(document.getElementById('stage'));
const {vm,renderer:r}=player,rt=vm.runtime;
await player.loadProject(Uint8Array.from(atob(data),c=>c.charCodeAt(0)).buffer);
vm.setCompilerOptions({enabled:true,warpTimer:false});
r.setUseHighQualityRender(true);vm.start();
const t=rt.targets.find(t=>!t.isStage),v=t.variables;
const old=r.isTouchingColor;
let bits=[];
r.isTouchingColor=function(...args){const ans=old.apply(this,args);bits.push([t.x,Number(ans)]);return ans};
let ref; const out=[];
for(const w of widths){
 r.resize(w,Math.round(w*.75));
 bits=[];
 const start=performance.now();
 vm.greenFlag();
 if(!rt.threads.some(t=>t.isCompiled))throw Error('compile failed');
 let steps=0;
 do{rt._step();if(++steps>1000)throw Error('timeout')}while(rt.threads.some(t=>!t.updateMonitor));
 const ms=performance.now()-start;
 const skin=r._allSkins[r._penSkinId];
 let changed=0;
 if(demo){
  const gl=r.gl,pixels=new Uint8Array(400*300*4);
  gl.bindFramebuffer(gl.FRAMEBUFFER,skin._framebuffer.framebuffer);
  gl.readPixels(Math.floor(240*skin.renderQuality)-200,Math.floor(180*skin.renderQuality)-150,400,300,gl.RGBA,gl.UNSIGNED_BYTE,pixels);
  gl.bindFramebuffer(gl.FRAMEBUFFER,null);
  if(!pixels.some(x=>x))throw Error("blank");
  if(!ref)ref=pixels;
  for(let i=0;i<pixels.length;i+=4)if(pixels[i+3]!==ref[i+3])changed++;
 }
 out.push({w,changed,got:+v.width.value,real:skin._size[0],ms,bits,err:r.gl.getError()});
}
r.draw();
return out;
},{data:fs.readFileSync(root+id+'/build/project.sb3').toString('base64'),widths,demo:id==='cal-show'});
fs.writeFileSync(root+id+'/results.json',JSON.stringify(results));
const errors=results.filter(x=>x.changed||x.got!==x.w||x.real!==x.w||x.err||x.bits.length!==11);
console.log('runs',results.length,'errors',errors.length,'median',results.map(x=>x.ms).sort((a,b)=>a-b)[results.length>>1],JSON.stringify((errors.length?errors:results).slice(0,4)));
if(errors.length)process.exitCode=1;
if(process.env.DEMO)await page.screenshot({path:root+id+'/shot.png'});
}finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
