// Loaded in the local player and serialized into the editor bridge.
// Only the two mailbox variables have setters. No VM instruction hooks.
function createRuntime(vm, send) {
    'use strict';
    const targets = () => vm.runtime.targets || [];
    const scalar = v => typeof v === 'string' || typeof v === 'boolean' || Number.isFinite(v);
    const checked = (n, max) => {
        if (!Number.isSafeInteger(n) || n < 0 || n > max) throw Error('Invalid range');
        return n;
    };
    const list = v => v.type === 'list';
    function entries() {
        return targets().flatMap(t => Object.entries(t.variables || {})
            .filter(([,v]) => !v.type || list(v))
            .map(([id,v]) => ({target:t.id, sprite:t.getName?.() || t.sprite?.name, id, v})));
    }
    function access(method, opts = {}) {
        const all = entries();
        if (method === 'runtime.list') return all.map(({target,sprite,id,v}) =>
            ({target,sprite,id,name:v.name,type:list(v)?'list':'variable',length:list(v)?v.value.length:undefined}));
        const matches = all.filter(({target,id,v}) =>
            (opts.target === undefined || opts.target === target) &&
            (opts.id !== undefined ? id === opts.id : v.name === opts.name));
        if (matches.length !== 1) throw Error('Unknown or ambiguous variable. Specify target and id.');
        const v = matches[0].v;
        if (!list(v)) {
            if (method === 'runtime.read') return v.value;
            if (method !== 'runtime.write' || !scalar(opts.value)) throw Error('Invalid variable write');
            v.value = opts.value;
            return v.value;
        }
        const a = v.value;
        const i = checked(opts.offset ?? 0,a.length);
        if (method === 'runtime.read') {
            const count = checked(opts.count ?? Math.min(65536,a.length-i),65536);
            return a.slice(i,i+count);
        }
        const values = opts.value;
        if (method !== 'runtime.write' || !Array.isArray(values) || !values.every(scalar))
            throw Error('List writes require an array of scalar values');
        const remove = checked(opts.deleteCount ?? values.length,a.length-i);
        const length = a.length - remove + values.length;
        checked(length,200000);
        if (v.name === '__scl_memory' && (length !== a.length ||
            !values.every(x => Number.isInteger(x) && x >= 0 && x <= 255)))
            throw Error('Guest memory requires fixed-length byte writes');
        // Preserve the array identity cached by compiled scripts.
        const tail = remove === values.length ? null : a.slice(i+remove);
        for(let k=0;k<values.length;k++) a[i+k]=values[k];
        if(tail) {
            for(let k=0;k<tail.length;k++) a[i+values.length+k]=tail[k];
            a.length=length;
        }
        v._monitorUpToDate = false;
        return length;
    }

    const vars = Object.fromEntries(entries().filter(({v}) => v.name.startsWith('__scrpp_io_') ||
        v.name==='__scl_memory').map(({v}) => [v.name,v]));
    const slot = key => vars['__scrpp_io_'+key];
    const number = key => Number(slot(key).value)|0;
    const memory = () => vars.__scl_memory.value;
    let serial=0, pending, saved, failed=false;
    let batch=[], bytesQueued=0;
    function flush() {
        if(!batch.length)return;
        send({event:'scrppIO',body:batch});
        batch=[];
        bytesQueued=0;
    }
    const hooks=[];
    function watch(v, onWrite) {
        if (!v) return;
        let value = v.value;
        Object.defineProperty(v,'value',{configurable:true,enumerable:true,get:()=>value,set:x=>{
            value=x;
            try {onWrite(Number(x));} catch(e) {fail(e.message);}
        }});
        hooks.push(()=>Object.defineProperty(v,'value',{configurable:true,enumerable:true,writable:true,value}));
    }
    function fail(message) {
        if(!failed) console.error('sCr++ terminal:',message);
        failed=true;
        pending=saved=null;
        if(slot('pending')) slot('pending').value=2;
    }
    function copy(ptr,bytes) {
        if(!bytes.length)return;
        checked(ptr-1,memory().length-bytes.length);
        for(let i=0;i<bytes.length;i++) memory()[ptr-1+i]=bytes[i];
    }
    function submit(op) {
        if (!op || failed || number('pending')!==2) return;
        if (pending) throw Error('Overlapping stream requests');
        const fd=number('fd'), ptr=number('ptr'), len=checked(number('bytes'),200000);
        const n=checked(number('n'),200000), arg=number('arg');
        const id=number('wait') ? ++serial : 0;
        // Snapshot before returning to the VM, even for asynchronous output.
        let data='';
        if(len) {
            const a=memory();
            checked(ptr-1,a.length-len);
            for(let i=0;i<len;i++) data+=(Number(a[ptr-1+i])&255).toString(16).padStart(2,'0');
        }
        if(id) pending={id,ptr,capacity:len || n,fd};
        slot('pending').value=id?1:0;
        if(!batch.length)queueMicrotask(flush);
        batch.push({id,fd,op,n,arg,data});
        bytesQueued+=data.length;
        if(id || batch.length>=256 || bytesQueued>=262144)flush();
    }
    function reply(body) {
        if(body.error) {fail(body.error);return;}
        if(!pending || pending.id!==body.id) return;
        const {ptr,capacity,fd}=pending;
        const bytes=Uint8Array.from(body.data.match(/../g)||[],s=>parseInt(s,16));
        let result=body.result;
        if(!fd && bytes.length) {
            if(ptr) {checked(bytes.length,capacity);copy(ptr,bytes);}
            else {saved=bytes;result=bytes.length;}
        }
        slot('state').value=body.state;
        slot('result').value=result;
        pending=null;
        slot('pending').value=0;
    }
    function reset() {
        batch=[];bytesQueued=0;
        pending=saved=null;
        failed=false;
        slot('pending').value=0;
        send({event:'scrppReset'});
    }
    if(slot('op') && slot('pending') && vars.__scl_memory) {
        watch(slot('op'),submit);
        watch(slot('copy'),ptr=>{if(saved)copy(ptr,saved);saved=null;});
        vm.runtime.on('PROJECT_START',reset);
        // Drain output before the debug engine reports termination.
        vm.runtime.on('PROJECT_RUN_STOP',flush);
    }
    return {
        handle(message) {
            if(message.event==='scrppIOResult') {
                try {reply(message.body);} catch(e) {fail(e.message);}
                return true;
            }
            if(!['runtime.list','runtime.read','runtime.write'].includes(message.method))return false;
            send({id:message.id,result:access(message.method,message.args?.[0])});
            return true;
        },
        dispose() {
            if(pending) fail('Disconnected');
            vm.runtime.removeListener?.('PROJECT_START',reset);
            vm.runtime.removeListener?.('PROJECT_RUN_STOP',flush);
            for(const restore of hooks)restore();
        }
    };
}
if(typeof module==='object' && module.exports)module.exports={createRuntime};
