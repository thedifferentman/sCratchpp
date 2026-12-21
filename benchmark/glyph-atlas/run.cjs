const pw = require(process.env.PW || 'playwright-core');
const fs = require('fs');
const root = 'build/glyph-atlas/';
const scale = Number(process.env.SCALE || 2);
const output = root + scale + 'x/';
const repeats = Number(process.env.REPEATS || 1);
fs.mkdirSync(output,{recursive:true});

async function measure(browser,id,iteration){
 const p=await browser.newPage({viewport:{width:480*scale,height:360*scale}});
 try {
 const errors=[];
 p.on('pageerror',e=>errors.push(e.message));
 p.on('console',m=>{if(m.type()==='error')errors.push(m.text().slice(0,200))});
 await p.setContent('<body style="margin:0"><div id="stage" style="width:100vw;height:100vh"></div></body>');
 await p.addScriptTag({path:'debugger/player/vendor/scaffolding-with-music.js'});
 const result=await p.evaluate(async data=>{
    const player=new Scaffolding.Scaffolding();
    player.setup();player.appendTo(document.getElementById('stage'));
    const {vm,renderer}=player,rt=vm.runtime,gl=renderer.gl;
    const input=Uint8Array.from(atob(data),x=>x.charCodeAt(0)).buffer;
    const buf=new Uint8Array(4);
    const sync=()=>{gl.bindFramebuffer(gl.FRAMEBUFFER,null);gl.readPixels(0,0,1,1,gl.RGBA,gl.UNSIGNED_BYTE,buf)};
    renderer.draw();sync();
    const start=performance.now();
    await player.loadProject(input);
    const skins=Object.values(renderer._allSkins).filter(s=>s?._svgImage);
    await Promise.all(skins.map(s=>s._svgImageLoaded?Promise.resolve():s._svgImage.decode()));
    const load=performance.now()-start;
    vm.setCompilerOptions({enabled:true,warpTimer:false});
    renderer.setUseHighQualityRender(true);
    vm.start();
    const t=rt.targets.find(t=>!t.isStage);
    const vars=Object.fromEntries(Object.values(t.variables).map(v=>[v.name,v]));
    const run=()=>{
        const t0=performance.now();
        vm.greenFlag();
        if(!rt.threads.some(t=>t.isCompiled))throw Error('compiler disabled');
        let steps=0;
        do{rt._step();if(++steps>5000)throw Error('timeout')}while(rt.threads.some(t=>!t.updateMonitor));
        if(vars.__scl_status.value!=='done')throw Error('project failed');
        renderer.draw();sync();
        return performance.now()-t0;
    };
    const cold=run();
    const samples=[];
    for(let i=0;i<24;i++){
        await new Promise(requestAnimationFrame);
        sync();
        const time=run();
        if(i>=7)samples.push(time);
    }
    let stamps=0;
    const viewport=gl.viewport, views=[];
    gl.viewport=function(x,y,w,h){
        views.push([x,y,w,h,...gl.getParameter(gl.VIEWPORT)]);
        viewport.call(this,x,y,w,h);
        views[views.length-1].splice(4,4,...gl.getParameter(gl.VIEWPORT));
    };
    const original=renderer.penStamp;
    renderer.penStamp=function(...args){stamps++;return original.apply(this,args)};
    run();
    renderer.penStamp=original;gl.viewport=viewport;
    const mips=skins.flatMap(s=>s._scaledMIPs.flatMap((tex,i)=>{
        const f=2**(i-8);
        return tex?[[Math.floor(s.size[0]*f),Math.floor(s.size[1]*f)]]:[];
    }));
    for(const skin of Object.values(renderer._allSkins)) if(skin?._textureSize && skin._costumeResolution) mips.push([...skin._textureSize]);
    const mib=mips.reduce((n,[w,h])=>n+w*h*4,0)/1048576;
    return {views,viewportMax:[...gl.getParameter(gl.MAX_VIEWPORT_DIMS)],quality:renderer._allSkins[renderer._penSkinId].renderQuality,load,cold,median:samples.slice().sort((a,b)=>a-b)[8],samples,mib,mips,stamps,
      gpu:gl.getParameter(gl.getExtension('WEBGL_debug_renderer_info').UNMASKED_RENDERER_WEBGL),
      glError:gl.getError(),max:gl.getParameter(gl.MAX_TEXTURE_SIZE),options:rt.runtimeOptions};
 },fs.readFileSync(root+id+'/build/project.sb3').toString('base64'));
 if(!iteration)await p.screenshot({path:output+id+'.png'});
 result.errors=errors;
 fs.writeFileSync(output+id+'-'+iteration+'.json',JSON.stringify(result));
 console.log(id,iteration,...[result.load,result.cold,result.median,result.mib].map(x=>x.toFixed(2)),result.stamps,result.glError,errors.length);
 }finally{await p.close()}
}
(async()=>{
 const ids=process.argv.slice(2);
 if(!ids.length)ids.push(...fs.readdirSync(root).filter(id=>fs.existsSync(root+id+'/meta.json')));
 const browser=await pw.chromium.launch({channel:'msedge',args:['--enable-unsafe-swiftshader']});
 try{
  for(let i=0;i<repeats;i++)for(const id of ids.slice(i%ids.length).concat(ids.slice(0,i%ids.length))){
    try{await measure(browser,id,i)}catch(e){console.error(id,e);process.exitCode=1}
  }
 }finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
