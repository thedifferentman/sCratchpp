'use strict';
const vscode = require('vscode');
const path = require('node:path');
const fs = require('node:fs');

// DAP owns the adapter's stdin/stdout. A local pseudoterminal supplies
// cooked UTF-8 lines without feeding user input into the debugger protocol.
function streamTerminal(session,closed) {
    const writer=new vscode.EventEmitter();
    let opened=false, pending='\x1b[?25l', buffer='', disposed=false, reading=false;
    function emit(text) {
        if(opened)writer.fire(text);
        else pending+=text;
    }
    function write(s) {
        // Prevent guest text from changing terminal settings via OSC/CSI.
        emit(s.replace(/[\x00-\x08\x0b\x0c\x0e-\x1f\x7f-\x9f]/g,'').replace(/\r?\n/g,'\r\n'));
    }
    function setReading(value) {
        if(reading===value)return;
        reading=value;
        emit(reading?'\x1b[?25h':'\x1b[?25l');
    }
    function submit(text) {
        setReading(false);
        session.customRequest('scrppInput',{text}).then(undefined,e=>write(String(e)+'\n'));
    }
    const pty={
        onDidWrite:writer.event,
        open() {opened=true;writer.fire(pending);pending='';},
        close() {
            if(reading&&!disposed)submit(null);
            writer.dispose();
            closed();
        },
        handleInput(data) {
            if(disposed){term.dispose();return;}
            if(data.includes('\x03')) {
                void vscode.debug.stopDebugging(session);
                return;
            }
            if(!reading)return;
            // A paste is one input event. Send all complete lines together;
            // keep a final unterminated line editable on the next read.
            let lines='';
            for(const ch of data.replace(/\r\n/g,'\n').replace(/\x1b\[[0-9;]*[a-zA-Z~]/g,'')) {
                if(ch==='\r'||ch==='\n') {
                    write(lines?buffer+'\n':'\n');
                    lines+=buffer+'\n';buffer='';
                } else if(ch==='\x7f'||ch==='\b') {
                    const chars=Array.from(buffer);
                    const last=chars.pop();
                    if(last&&!lines)emit('\b \b'.repeat(/[\u3000-\u9fff\uff01-\uff60]|\p{Extended_Pictographic}/u.test(last)?2:1));
                    buffer=chars.join('');
                } else if(ch==='\x04'||ch==='\x1a') {
                    if(lines)write(buffer);
                    submit((lines+buffer)||null);buffer='';return;
                } else if(ch>=' '||ch==='\t') {
                    buffer+=ch;
                    if(!lines)write(ch);
                }
            }
            if(lines)submit(lines);
        }
    };
    const term=vscode.window.createTerminal({name:'sCr++ · '+session.name,pty});
    term.show(true);
    return {
        accept(body) {
            if(body.text)write(body.text);
            if(body.read===false) {
                buffer='';
                setReading(false);
            } else if(body.read&&!reading) {
                setReading(true);
                if(buffer)write(buffer);
                term.show(false);
            }
        },
        finish() {
            disposed=true;
            setReading(false);
            write('\n[Session ended. Press any key to close.]\n');
        },
        dispose(){disposed=true;term.dispose();}
    };
}

function activate(context) {
    const terminals=new Map();
    const panels=new Map();
    context.subscriptions.push(vscode.commands.registerCommand('scratch-llvm.copyRuntimeURL',async()=>{
        const session=vscode.debug.activeDebugSession;
        if(session?.type!=='scratch-llvm')return;
        const {url}=await session.customRequest('scrppRuntimeURL');
        await vscode.env.clipboard.writeText(url);
    }));
    context.subscriptions.push(vscode.debug.registerDebugConfigurationProvider('scratch-llvm', {
        resolveDebugConfiguration(_folder, config) {
            return {...config, embeddedPlayer:true, noOpen:true, port:0, turbowarp:undefined};
        }
    }));
    context.subscriptions.push(vscode.debug.registerDebugAdapterTrackerFactory('scratch-llvm', {
        createDebugAdapterTracker(session) {
            return {onDidSendMessage(message) {
                if(message.event==='scrppTerminal'){
                    if(message.body.read===false&&!terminals.has(session.id))return;
                    if(!terminals.has(session.id))terminals.set(session.id,
                        streamTerminal(session,()=>terminals.delete(session.id)));
                    terminals.get(session.id).accept(message.body);
                    return;
                }
                if(message.event!=='scrppPlayer')return;
                const url=new URL(message.body.url);
                if(url.protocol!=='http:'||url.hostname!=='127.0.0.1'||!/^\/\w{48}\/player.html$/.test(url.pathname))return;
                if(panels.has(session.id))return;
                const panel=vscode.window.createWebviewPanel('scrppPlayer','sCr++ · '+session.name,
                    vscode.ViewColumn.Beside,{enableScripts:true,retainContextWhenHidden:true,localResourceRoots:[]});
                panels.set(session.id,panel);
                panel.webview.html=`<!doctype html><html><head><meta charset="utf-8"><meta http-equiv="Content-Security-Policy" content="default-src 'none'; frame-src ${url.origin}; style-src 'unsafe-inline';"><style>html,body,iframe{width:100%;height:100%;padding:0;margin:0;border:0;overflow:hidden}</style></head><body><iframe title="sCr++ 舞台" src="${url.href}" allow="autoplay" sandbox="allow-scripts allow-same-origin allow-pointer-lock allow-downloads"></iframe></body></html>`;
                panel.onDidDispose(()=>{if(panels.delete(session.id))void vscode.debug.stopDebugging(session);});
            }};
        }
    }));
    context.subscriptions.push(vscode.debug.onDidTerminateDebugSession(session=>{
        terminals.get(session.id)?.finish();terminals.delete(session.id);
        const panel=panels.get(session.id);panels.delete(session.id);panel?.dispose();
    }));
    context.subscriptions.push({dispose(){for(const term of terminals.values())term.dispose();terminals.clear();for(const panel of panels.values())panel.dispose();panels.clear();}});
    context.subscriptions.push(vscode.debug.registerDebugAdapterDescriptorFactory('scratch-llvm', {
        createDebugAdapterDescriptor(session) {
            // Packaged VSIX has runtime/. Development checkout uses ../.
            let entry = path.join(context.extensionPath, 'runtime', 'scratch-debug.cjs');
            if (!fs.existsSync(entry)) entry = path.join(context.extensionPath, '..', 'scratch-debug.cjs');
            if (!fs.existsSync(entry)) throw new Error('Scratch LLVM debugger runtime missing. Rebuild and reinstall the VSIX.');
            const workspace = session.workspaceFolder?.uri.fsPath;
            const run = session.configuration.mode === 'run' || session.configuration.noDebug;
            const node = session.configuration.node || process.execPath;
            const args = [run ? 'run' : 'debug', '--dap', '--no-build', '--node', node, '--debugger', entry];
            if (workspace) args.push('--manifest', path.join(workspace, 'sCrpp.toml'));
            if (!run && session.configuration.lldbDap) args.push('--lldb-dap', session.configuration.lldbDap);
            if (!run && session.configuration.lldbPython) args.push('--lldb-python', session.configuration.lldbPython);
            const executable = session.configuration.scrate || 'scrate';
            return new vscode.DebugAdapterExecutable(executable, args, {
                env: {ELECTRON_RUN_AS_NODE: '1'}, cwd: workspace
            });
        }
    }));
}
module.exports = {activate, deactivate() {}};
