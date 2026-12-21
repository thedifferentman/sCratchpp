'use strict';
const {spawn} = require('node:child_process');
const readline = require('node:readline');
const {StringDecoder} = require('node:string_decoder');

// One process per green flag. Native streams retain format flags and any
// unconsumed input between requests, independent of the DAP and VM clocks.
class Terminal {
    constructor(result, event, cli=false) {
        this.result=result;
        this.event=event;
        this.cli=cli;
        this.input=[];
        this.eof=false;
        this.decoders=[null,new StringDecoder(),new StringDecoder()];
    }
    start() {
        const executable=process.env.SCRPP_IO_HOST || 'scratch-io';
        const child=this.child=spawn(executable,[],{windowsHide:true,stdio:['pipe','pipe','pipe']});
        const failed=e=>{
            if(child!==this.child)return;
            this.complete();
            const error='scratch-io: '+e.message;
            this.result({error});
            this.event({event:'output',body:{category:'stderr',output:error+'\n'}});
        };
        child.on('error',failed);
        child.on('exit',code=>failed(Error('unexpected exit '+code)));
        child.stdin.on('error',failed);
        child.stderr.on('data',s=>{if(child===this.child)this.event({event:'output',body:{category:'stderr',output:String(s)}});});
        readline.createInterface({input:child.stdout}).on('line',line=>{
            if(child!==this.child)return;
            if(line==='input') {
                // Stop may have raced the native stream's first read.
                if(this.done) {this.complete();return;}
                this.waiting=true;
                if(this.cli && !this.reader) {
                    const reader=this.reader=readline.createInterface({input:process.stdin,terminal:false});
                    reader.on('line',s=>this.feed(s+'\n'));
                    reader.on('close',()=>{if(this.reader===reader)this.feed(null);});
                }
                this.drain();
                return;
            }
            const [id,fd,state,result,data]=line.split(' ');
            if(id==='-1') {
                this.complete();
                return;
            }
            if(+fd && data) {
                const channel=fd==='1'?1:2;
                const bytes=Buffer.from(data,'hex');
                if(this.cli)(channel===1?process.stdout:process.stderr).write(bytes);
                else {
                    const text=this.decoders[channel].write(bytes);
                    if(text)this.event({event:'scrppTerminal',body:{fd:channel,text}});
                }
            }
            if(+id)this.result({id:+id,state:+state,result:+result,data:+fd?'':data});
        });
    }
    finish(done) {
        this.done=done;
        if(!this.child || this.waiting)return this.complete();
        this.child.stdin.write('-1 1 0 0 0\n');
    }
    complete() {
        const done=this.done;
        this.reset();
        done?.();
    }
    submit({id,fd,op,n,arg,data}) {
        // Only the data protocol crosses the process boundary.
        if(![id,fd,op,n,arg].every(Number.isSafeInteger) || id<0 || fd<0 || fd>3 ||
           op<1 || op>255 || n<0 || n>200000 || typeof data!=='string' || data.length>400000 ||
           data.length%2 || /[^0-9a-f]/.test(data)) {
            this.result({error:'Invalid stream request'});return;
        }
        if(!this.child)this.start();
        this.child.stdin.write([id,fd,op,n,arg,data].join(' ')+'\n');
    }
    feed(text) {
        // DAP accepts one response per read. CLI stdin can also be a pipe.
        if(!this.cli&&!this.waiting)return;
        if(text===null)this.eof=true;
        else if(typeof text==='string' && !this.eof) {
            const b=Buffer.from(text);
            for(let i=0;i<b.length;i+=65536)this.input.push(b.subarray(i,i+65536).toString('hex'));
        }
        this.drain();
    }
    drain() {
        if(!this.waiting)return;
        if(!this.input.length && !this.eof) {
            if(!this.cli)this.event({event:'scrppTerminal',body:{read:true}});
            return;
        }
        this.waiting=false;
        this.child.stdin.write((this.input.shift() || '')+'\n');
    }
    reset() {
        const child=this.child;
        this.child=null;
        this.done=null;
        if(child)child.kill();
        this.input.length=0;
        this.eof=this.reader?.closed || false;
        this.waiting=false;
        for(const d of this.decoders) d?.end();
        if(child&&!this.cli)this.event({event:'scrppTerminal',body:{read:false}});
    }
    close() {
        this.reset();
        const reader=this.reader;
        this.reader=null;
        reader?.close();
    }
}
module.exports={Terminal};
