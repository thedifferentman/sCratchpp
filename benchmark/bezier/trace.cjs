const fs=require('fs');
const deps=require('module').createRequire(require('path').resolve('tests/vm_runner.cjs'));
const VM=deps('turbowarp-vm'),Storage=deps('scratch-storage'),assert=require('node:assert/strict');
const dir='build/bezier/';
const gallery=Object.values(JSON.parse(fs.readFileSync(dir+'cases.json')));
let seed=40302;
const r=n=>{seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed%(2*n+1)-n};
const cases=[...gallery];
for(let i=0;i<512;i++){
 let p=Array.from({length:8},(_,j)=>r(j%2?180:240));
 if(i%8===0)p.splice(6,2,...p.slice(0,2));
 if(i%8===1)for(let j=1;j<8;j+=2)p[j]=30;
 if(i%8===2)p.splice(2,4,...p.slice(0,2),...p.slice(6,8));
 if(i%8===3)p.splice(6,2,p[0]+1,p[1]);
 if(i%8===4)p=p.map(x=>Math.round(x/64)||0);
 cases.push(p);
}
const fraction=cases.map(p=>p.map((v,j)=>v*0.83+[0.1234,-0.169][j%2]));
fs.writeFileSync(dir+'stress.json',JSON.stringify(cases));
async function test(mode){
 const vm=new VM();
 vm.attachStorage(new (Storage.ScratchStorage||Storage)());vm.setTurboMode(true);
 vm.setCompilerOptions({enabled:true,warpTimer:false});
 vm.on('COMPILE_ERROR',(_,err)=>{throw err});
 vm.start();
 try{
 await vm.loadProject(fs.readFileSync(dir+mode+'-255/build/project.sb3'));
 const rt=vm.runtime,pen=rt.ext_pen,vars=Object.fromEntries(rt.targets.flatMap(t=>Object.values(t.variables).map(v=>[v.name,v])));
 const down=pen._penDown.bind(pen),onMove=pen._onTargetMoved;
 let paths=[];
 pen._penDown=t=>{paths.push([[t.x,t.y]]);down(t)};
 pen._onTargetMoved=(t,...args)=>{paths.at(-1).push([t.x,t.y]);onMove(t,...args)};
 const run=(inputs)=>{
  paths=[];vm.greenFlag();assert(rt.threads.some(t=>t.isCompiled));
  vars['curves::points'].value=inputs.flat().map(String);
  do{rt._step()}while(rt.threads.some(t=>!t.updateMonitor));
  assert.equal(vars.__scl_status.value,'done');
  assert.equal(paths.length,inputs.length);
  for(let i=0;i<paths.length;i++){
   assert.deepEqual(paths[i][0],inputs[i].slice(0,2));
   if(inputs===cases)assert.deepEqual(paths[i].at(-1),inputs[i].slice(-2));
   assert(paths[i].length<257);
  }
  assert.equal(vars.stack?.value.length||0,0);
 };
 run(cases);
 console.log(mode,paths.slice(0,12).map(p=>p.length-1),paths.reduce((s,p)=>s+p.length-1,0));
 fs.writeFileSync(dir+mode+'.trace.json',JSON.stringify(paths));
 run(fraction);
 let drift=0;
 for(const [i,path] of paths.entries()){
   const [x,y]=path.at(-1);
   drift=Math.max(drift,Math.hypot(x-fraction[i][6],y-fraction[i][7]));
   assert(path.every(point=>point.every(Number.isFinite)));
 }
 console.log(mode,'fractional endpoint drift',drift);
 assert(drift<1e-6);
 }finally{vm.stopAll();vm.quit()}
}
(async()=>{for(const name of ['dc','fd','dcgeom','fdgeom'])await test(name)})().then(()=>process.exit(0)).catch(e=>{console.error(e);process.exit(1)})
