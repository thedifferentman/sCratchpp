'use strict';
// node debugger/tests/host_io.cjs project.sb3 [compiled|debug|scratch] [input ...]
const fs=require('node:fs'),assert=require('node:assert/strict');
const {once}=require('node:events');
const {Bridge}=require('../llvmdbg.cjs');
const {createRuntime}=require('../runtime.js');
const {create}=require('../engine.js');
const [project,mode='compiled',...inputs]=process.argv.slice(2);
const VM=require('../../tests/node_modules/'+(mode==='scratch'?'scratch-vm':'turbowarp-vm'));
const Storage=require('../../tests/node_modules/scratch-storage');
const sleep=ms=>new Promise(resolve=>setTimeout(resolve,ms));
(async()=>{
 const vm=new VM();
 vm.attachStorage(new (Storage.ScratchStorage||Storage)());
 const debug=mode==='debug',log=['','',''];
 let engine,runtime,reader,peer,stopped=false,compiled=0,reads=0,feed=false,finished=false;
 const bridge=new Bridge({project,noDebug:!debug,embeddedPlayer:true},msg=>{
    if(msg.event==='scrppTerminal') {
        const {text,fd,read}=msg.body;
        if(read) {++reads;feed=true;}
        else if(text)log[fd]+=text;
    }else if(msg.event==='scrppRunStopped')finished=true;
    else if(msg.event==='output') console.error(msg.body.output);
 });
 try {
    await bridge.listen();
    await vm.loadProject(fs.readFileSync(project));
    vm.setTurboMode(true);
    if(mode!=='scratch')vm.setCompilerOptions({enabled:mode==='compiled',warpTimer:false});
    const push=vm.runtime._pushThread;
    vm.runtime._pushThread=function(...args){const t=push.apply(this,args);if(t.isCompiled&&!t.updateMonitor)++compiled;return t;};
    peer=new WebSocket(bridge.runtimeURL.replace(/runtime$/,'socket'));
    await once(peer,'open');
    const send=m=>peer.send(JSON.stringify(m));
    runtime=createRuntime(vm,send);
    peer.onmessage=e=>runtime.handle(JSON.parse(e.data));
    vm.runtime.on('PROJECT_RUN_STOP',()=>send({event:'scrppRunStopped'}));
    if(debug)engine=create(vm,bridge.map,msg=>{
        if(msg.event==='stopped'){stopped=true;setImmediate(()=>engine.continue());}
    });
    send({event:'ready'});await bridge.ready;
    reader=new WebSocket(bridge.runtimeURL);
    await once(reader,'open');
    let id=0;
    async function request(method,arg){
        const reply=once(reader,'message');
        reader.send(JSON.stringify({id:++id,method,args:[arg]}));
        const result=JSON.parse((await reply)[0].data);
        assert.equal(result.error,undefined);return result.result;
    }
    const entries=await request('runtime.list');
    assert(entries.some(e=>e.name==='__scl_memory'&&e.type==='list'));
    const state=Object.values(vm.runtime.targets.find(t=>!t.isStage).variables);
    const value=name=>state.find(v=>v.name===name)?.value;
    bridge.terminal.feed('unrequested\n');
    vm.start();
    if(debug)engine.start({stopOnEntry:true});else vm.greenFlag();
    const start=Date.now();
    while(!finished && Date.now()-start<15000) {
        if(feed) {
            feed=false;
            assert.equal(await request('runtime.read',{name:'__scl_status'}),'running');
            await request('runtime.write',{name:'exit_code',value:7});
            assert.equal(value('exit_code'),7);
            await request('runtime.write',{name:'exit_code',value:0});
            bridge.terminal.feed(inputs.length?inputs.shift()+'\n':null);
        }
        vm.runtime._step();await sleep(2);
    }
    assert(finished,'host did not flush output on stop');
    assert.equal(bridge.terminal.waiting,false);
    assert.equal(bridge.terminal.input.length,0);
    console.log(JSON.stringify({mode,compiled,reads,status:value('__scl_status'),exit:value('exit_code'),stdout:log[1],stderr:log[2],ms:Date.now()-start}));
    assert.equal(value('__scl_status'),'done');assert.equal(Number(value('exit_code')),0);
    if(debug)assert(stopped);
    if(mode==='compiled')assert(compiled>0);
    assert.equal(await request('runtime.read',{name:'__scl_status'}),'done');
    await request('runtime.write',{name:'exit_code',value:7});
    assert.equal(value('exit_code'),7);
    await request('runtime.write',{name:'__scl_memory',offset:12,value:[23,42]});
    assert.deepEqual(await request('runtime.read',{name:'__scl_memory',offset:12,count:2}),[23,42]);
    if(process.env.EXPECT_OUT)assert.equal(log[1],process.env.EXPECT_OUT);
    if(process.env.EXPECT_ERR!==undefined)assert.equal(log[2],process.env.EXPECT_ERR);
 } finally {
    engine?.dispose();runtime?.dispose();vm.stopAll();vm.quit();reader?.close();peer?.close();bridge.close();
 }
})().catch(e=>{console.error(e);process.exitCode=1;});
