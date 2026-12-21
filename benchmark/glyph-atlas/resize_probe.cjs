const pw=require(process.env.PW||'playwright-core'),fs=require('fs');
const root='build/glyph-atlas/resize-probe/';
(async()=>{
 const browser=await pw.chromium.launch({channel:'msedge'});
 try{
 const page=await browser.newPage({viewport:{width:960,height:720}});
 await page.setContent('<body style="margin:0"><div id="stage" style="width:960px;height:720px"></div></body>');
 await page.addScriptTag({path:'debugger/player/vendor/scaffolding-with-music.js'});
 const result=await page.evaluate(async data=>{
   const stage=document.getElementById('stage');
   const player=new Scaffolding.Scaffolding();
   player.setup();player.appendTo(stage);
   const {vm,renderer:r}=player,rt=vm.runtime;
   await player.loadProject(Uint8Array.from(atob(data),c=>c.charCodeAt(0)).buffer);
   const svg=Object.values(r._allSkins).filter(s=>s?._svgImage);
   await Promise.all(svg.map(s=>s._svgImageLoaded?Promise.resolve():s._svgImage.decode()));
   vm.setCompilerOptions({enabled:true,warpTimer:false});
   r.setUseHighQualityRender(true);
   const dot=rt.targets.find(t=>t.getName()==='Dot');
   const e=rt.targets.find(t=>t.getName()==='Edge');
   const skin=r._allDrawables[e.drawableID].skin;
   const gl=r.gl,read=gl.readPixels;
   let reads=0, penReads=0;
   const twoD=CanvasRenderingContext2D.prototype.getImageData;
   let canvasReads=0;
   CanvasRenderingContext2D.prototype.getImageData=function(...args){canvasReads++;return twoD.apply(this,args)};
   gl.readPixels=function(...args){reads++;if(args[2]===r.canvas.width)penReads++;return read.apply(this,args)};
   const out=[];
   for(const [css,w,fresh] of [[960,960,true],[961,961,false],[960,960,false],[959,959,false],[1200,1200,false],[1200,1200,true],[1200,1201,false],[1200,1440,false],[960,960,true],[960,1920,false],[960,1921,false],[960,480,false],[960,960,true],[961,961,true],[1200,1200,true],[1440,1440,true]]){
     const h=Math.round(css*0.75);
     stage.style.width=css+'px';stage.style.height=h+'px';
     player.relayout();r.resize(w,Math.round(w*.75));
     if(fresh)vm.postIOData('mouse',{x:css*.625,y:h/2,canvasWidth:css,canvasHeight:h});
     r.draw();
     vm.greenFlag();
     if(!rt.threads.some(t=>t.isCompiled))throw Error('not compiled');
     for(let i=0;i<5&&rt.threads.length;i++)rt._step();
     const pen=r._allSkins[r._penSkinId];
     out.push({css:r.canvas.clientWidth,w:r.canvas.width,q:pen.renderQuality,fresh,mip:skin._largestMIPScale,...Object.fromEntries(Object.values(dot.variables).map(v=>[v.name,v.value])),reads,penReads,canvasReads});
   }
   return out;
 },fs.readFileSync(root+'project.sb3').toString('base64'));
 const assert=require('node:assert/strict');
 console.table(result);fs.writeFileSync(root+'results.json',JSON.stringify(result));
 assert(result.every(row=>row.reads===0 && row.mx===60 && row.my===0));
 assert.deepEqual(result.slice(0,4).map(row=>row.svg),[true,false,false,false]);
 assert.deepEqual(result.slice(0,4).map(row=>row.hit),[true,false,true,true]);
 assert(result.slice(12).every(row=>row.hit && !row.svg));
 }finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
