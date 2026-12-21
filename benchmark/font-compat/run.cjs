const fs=require("node:fs");
const {chromium}=require(process.env.PW || "playwright-core");
const root="build/font-compat/";
const layers=["scratch-storage","scratch-svg-renderer","scratch-vm"].map(n=>"tests/node_modules/"+n+"/dist/web/"+n+".js");
async function run(browser,mode,engine,shared) {
  const scratch=engine==="scratch";
  const scale=Number(process.env.SCALE||1);
  const page=shared || await browser.newPage({viewport:{width:480*scale,height:360*scale}});
  page.on("pageerror",err=>console.error(String(err).slice(0,400)));
  if(process.env.DEBUG)page.on("console",m=>{if(!m.text().includes("WebGL"))console.log(m.text().slice(0,160));});
  try{
    if(!shared) await page.setContent('<body style="margin:0"></body>');
    if(!shared) for(const path of scratch?[...layers,root+"package/dist/web/scratch-render.js"]:["debugger/player/vendor/scaffolding-with-music.js"])
        await page.addScriptTag({path});
    const pagesFile=root+mode+"/pages.json";
    const result=await page.evaluate(async ({data,engine,scratch,bench,pages,compare,mode})=>{
      const stage=document.createElement("div");
      stage.style.cssText="position:absolute;inset:0;width:100vw;height:100vh";
      document.body.appendChild(stage);
      let vm,r;
      const bytes=Uint8Array.from(atob(data),c=>c.charCodeAt(0)).buffer;
      if(scratch){
        const canvas=document.createElement('canvas');
        canvas.width=480;canvas.height=360;stage.appendChild(canvas);
        vm=new VirtualMachine();r=new ScratchRender(canvas);
        vm.attachRenderer(r);
        vm.attachStorage(new (ScratchStorage.ScratchStorage || ScratchStorage)());
        vm.attachV2BitmapAdapter(new ScratchSVGRenderer.BitmapAdapter());
        await vm.loadProject(bytes); vm.runtime.currentStepTime=vm.runtime.constructor.THREAD_STEP_INTERVAL_COMPATIBILITY;
      }else{
        const player=new Scaffolding.Scaffolding();
        player.setup();player.appendTo(stage);
        vm=player.vm;r=player.renderer;
        await player.loadProject(bytes);
        vm.setCompilerOptions({enabled:true,warpTimer:false});
        r.setUseHighQualityRender(engine==="hq");
      }
      const rt=vm.runtime,gl=r.gl||r._gl;
      const target=rt.targets.find(t=>!t.isStage);
      const vars=Object.values(target.variables);
      const get=name=>vars.find(v=>v.name===name)?.value;
      const run=()=>{
        vm.greenFlag();
        if(!scratch&&!rt.threads.some(t=>t.isCompiled))throw Error("compiler off");
        let steps=0;
        do{rt._step();if(++steps>2000)throw Error("timeout");}while(rt.threads.some(t=>!t.updateMonitor));
        if(get("__scl_status")!=="done")throw Error("VM "+get("__scl_status"));
        r.draw();
        return steps;
      };
      let penId,count=0,trace=[];
      const original=r.penStamp;
      r.penStamp=function(id,sprite){
        count++;penId=id;
        if(trace.length<2){
          const d=r._allDrawables[sprite];
          trace.push([target.x,target.y,target.direction,target.size,...d._position,...d.skin.rotationCenter]);
        }
        return original.call(this,id,sprite);
      };
      const steps=run();
      r.penStamp=original;
      if(!count)throw Error("No stamps");
      const pen=r._allSkins[penId];
      const [w,h]=pen._size;
      const px=new Uint8Array(w*h*4);
      const read=()=>{gl.bindFramebuffer(gl.FRAMEBUFFER,pen._framebuffer.framebuffer);
        gl.readPixels(0,0,w,h,gl.RGBA,gl.UNSIGNED_BYTE,px);gl.bindFramebuffer(gl.FRAMEBUFFER,null);};
      read();
      const canvas=document.createElement('canvas');
      canvas.width=w;canvas.height=h;
      const ctx=canvas.getContext('2d'),img=ctx.createImageData(w,h);
      for(let j=0;j<px.length;j+=4){
        for(let k=0;k<3;k++)img.data[j+k]=px[j+k]+255-px[j+3];
        img.data[j+3]=255;
      }
      ctx.putImageData(img,0,0);
      const stats=[];
      for(const [page,k,n,total,em] of pages){
        const asset=target.getCostumes()[page-1].asset;
        const bitmap=await createImageBitmap(new Blob([asset.data],{type:"image/png"}));
        const buffer=document.createElement("canvas");buffer.width=buffer.height=n*k;
        const g=buffer.getContext("2d");g.drawImage(bitmap,0,0);
        const atlas=g.getImageData(0,0,n*k,n*k).data;
        bitmap.close();
        const cols=Math.floor(w/n),batch=cols*Math.floor(h/n);
        let wrong=0,pixels=0,worst=0;
        for(let start=0;start<total;start+=batch){
          const size=Math.min(total-start,batch);
          get("compat::params").splice(0,5,page,k,n,start,size);
          run();read();
          for(let j=0;j<size;j++){
            const s=start+j,x0=(j%cols)*n,y0=Math.floor(j/cols)*n;
            let bad=0;
            for(let y=0;y<n;y++){
              let src=((y*k+Math.floor(s/k))*n*k+s%k)*4+3;
              let dst=((y+y0)*w+x0)*4+3;
              for(let x=0;x<n;x++,src+=4*k,dst+=4)if(atlas[src]!==px[dst])bad++;
            }
            if(bad)wrong++;
            worst=Math.max(worst,bad);pixels+=bad;
          }
        }
        stats.push({em,k,n,total,wrong,pixels,worst});
      }
      const samples=[];
      const sync=()=>{gl.bindFramebuffer(gl.FRAMEBUFFER,null);gl.readPixels(0,0,1,1,gl.RGBA,gl.UNSIGNED_BYTE,px);};
      if(compare){
        if(w!==480 || h!==360 || count!==344)throw Error("Unexpected workload");
        (window.jobs ||= []).push({mode,samples,measure(){
          sync();const start=performance.now();run();sync();
          return performance.now()-start;
        }});
        return;
      }
      if(bench){
        for(let i=0;i<42;i++){
          await new Promise(requestAnimationFrame);
          sync();const start=performance.now();run();sync();
          if(i>=11)samples.push(performance.now()-start);
        }
      }
      return {count,steps,w,h,stats,zoom:get("__scl_sh_zoom"),trace,samples,median:samples.slice().sort((a,b)=>a-b)[15],
        gpu:gl.getParameter(gl.getExtension("WEBGL_debug_renderer_info").UNMASKED_RENDERER_WEBGL),
        shot:canvas.toDataURL().split(",")[1]};
    },{engine,scratch,mode,compare:!!shared,pages:fs.existsSync(pagesFile)?JSON.parse(fs.readFileSync(pagesFile)):[],bench:!!process.env.BENCH,data:fs.readFileSync(root+mode+"/build/project.sb3").toString("base64")});
    if(shared)return;
    const name=root+mode+"/"+(process.env.SW?"sw-":"")+engine+(scale===1?"":"-"+scale);
    fs.writeFileSync(name+".png",Buffer.from(result.shot,"base64"));delete result.shot;
    fs.writeFileSync(name+".json",JSON.stringify(result));
    console.log(name,result.w,result.h,result.count,result.zoom,result.median,JSON.stringify(result.trace[0]));
    if(result.stats.length)console.table(result.stats);
  }finally{if(!shared)await page.close();}
}
// Rotate the ordering inside each frame so GPU load and clock changes
// affect all three projects over the same time interval.
async function compare(browser){
  const page=await browser.newPage({viewport:{width:480,height:360}});
  try{
    await page.setContent('<body style="margin:0"></body>');
    await page.addScriptTag({path:'debugger/player/vendor/scaffolding-with-music.js'});
    await run(browser,"direct","hq",page);
    await run(browser,"lever","tw",page);
    await run(browser,"compat","tw",page);
    const data=await page.evaluate(async()=>{
      const jobs=window.jobs;
      for(let i=0;i<114;i++){
        await new Promise(requestAnimationFrame);
        for(let j=0;j<jobs.length;j++){
          const job=jobs[(i+j)%jobs.length];
          const ms=job.measure();
          if(i>=21)job.samples.push(ms);
        }
      }
      return Object.fromEntries(jobs.map(({mode,samples})=>[mode,{
        samples,median:samples.slice().sort((a,b)=>a-b)[46]
      }]));
    });
    fs.writeFileSync(root+"compare.json",JSON.stringify(data));
    for(const [name,t] of Object.entries(data))console.log(name,t.median,t.median/data.direct.median);
  }finally{await page.close();}
}
(async()=>{
  const browser=await chromium.launch({channel:"msedge",args:process.env.SW?["--use-angle=swiftshader","--enable-unsafe-swiftshader"]:[]});
  try{for (const pair of process.argv.slice(2)){
    if(pair==="--compare")await compare(browser);
    else await run(browser,...pair.split("/"));
  }}
  finally{await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1;});
