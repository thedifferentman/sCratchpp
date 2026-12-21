'use strict';

const statusBox = document.getElementById('status');
const stage = document.getElementById('stage');

function loading(text) {
    statusBox.hidden = false;
    statusBox.dataset.state = 'loading';
    statusBox.textContent = text;
}

function showError(error) {
    statusBox.hidden = false;
    statusBox.dataset.state = 'error';
    statusBox.setAttribute('role', 'alert');
    statusBox.textContent = String(error.message || error);
}

function paint() {
    return new Promise(resolve => {
        // A retained, hidden VS Code webview can suspend animation frames.
        const timer = setTimeout(resolve, 100);
        requestAnimationFrame(() => requestAnimationFrame(() => {
            clearTimeout(timer);
            resolve();
        }));
    });
}

async function fetchChecked(url) {
    const response = await fetch(url);
    if (!response.ok) throw Error('加载失败：' + url + ' (HTTP ' + response.status + ')');
    return response;
}

function waitForSkin(skin) {
    if (!skin?._svgImage || skin._svgImageLoaded !== false) return;
    return new Promise((resolve, reject) => {
        const image = skin._svgImage;
        const finish = error => {
            clearTimeout(timer);
            image.removeEventListener('load', ok);
            image.removeEventListener('error', bad);
            if (error) reject(error);
            else resolve();
        };
        const ok = () => finish();
        const bad = () => finish(new Error('造型加载失败'));
        const timer = setTimeout(() => finish(new Error('造型加载超时')), 30000);
        image.addEventListener('load', ok);
        image.addEventListener('error', bad);
        if (skin._svgImageLoaded) ok();
    });
}

// Only the standalone CLI session owns the controls. VS Code owns its debugger UI.
function localControls(player) {
    const {vm} = player;
    const toolbar = document.createElement('header');
    toolbar.innerHTML = `
        <strong>sCr<span>++</span></strong>
        <output>正在加载</output>
        <div>
          <button disabled aria-label="重新运行" title="重新运行"><svg viewBox="0 0 16 16"><path d="M3 1v14l12-7z"/></svg><span>重新运行</span></button>
          <button disabled aria-label="停止" title="停止"><svg viewBox="0 0 16 16"><rect x="2" y="2" width="12" height="12" rx="2"/></svg><span>停止</span></button>
          <button aria-label="全屏" title="全屏"><svg viewBox="0 0 16 16"><path d="M1 6V1h5v2H3v3zm9-5h5v5h-2V3h-3zM1 10h2v3h3v2H1zm12 0h2v5h-5v-2h3z"/></svg><span>全屏</span></button>
        </div>`;
    document.body.classList.add('local');
    document.body.prepend(toolbar);
    const [restart, stop, fullscreen] = toolbar.querySelectorAll('button');
    const state = toolbar.querySelector('output');
    const update = (text, running = false) => {
        state.textContent = text;
        state.dataset.running = String(running);
        stop.disabled = !running;
    };
    const fit = () => {
        const width = vm.runtime.stageWidth || 480;
        const height = vm.runtime.stageHeight || 360;
        const space = Math.min(48, innerWidth * .06, innerHeight * .06);
        const scale = Math.max(0, Math.min((innerWidth - space) / width,
            (innerHeight - toolbar.offsetHeight - space) / height));
        stage.style.width = Math.floor(width * scale) + 'px';
        stage.style.height = Math.floor(height * scale) + 'px';
        // Scaffolding registers its window listener before ours, so it has just
        // measured the previous stage size. Recompute after applying both dimensions.
        if (stage.firstChild) player.relayout();
    };
    window.addEventListener('resize', fit);
    fit();
    let manuallyStopped = false;
    restart.onclick = () => {
        manuallyStopped = false;
        restart.blur();
        vm.greenFlag();
    };
    stop.onclick = () => {
        manuallyStopped = true;
        stop.blur();
        vm.stopAll();
        update('已停止');
    };
    fullscreen.hidden = !document.fullscreenEnabled;
    fullscreen.onclick = async () => {
        fullscreen.blur();
        try {
            if (document.fullscreenElement) await document.exitFullscreen();
            else await document.documentElement.requestFullscreen();
        } catch { update('无法切换全屏', !stop.disabled); }
    };
    document.addEventListener('fullscreenchange', () => {
        const text = document.fullscreenElement ? '退出全屏' : '全屏';
        fullscreen.setAttribute('aria-label', text);
        fullscreen.title = text;
        fullscreen.querySelector('span').textContent = text;
    });
    vm.on('PROJECT_RUN_START', () => update('运行中', true));
    vm.on('PROJECT_RUN_STOP', () => update(manuallyStopped ? '已停止' : '已结束'));
    return {
        ready() { fit(); restart.disabled = false; },
        close() { restart.disabled = true; update('会话已结束'); }
    };
}

async function startPlayer() {
    loading('正在初始化播放器…');
    await paint();
    const settings = await fetchChecked('settings.json').then(r => r.json());
    const player = new Scaffolding.Scaffolding();
    player.setup();
    preservePenResolution(player.renderer);
    const vm = player.vm;
    const controls = settings.local && settings.noDebug ? localControls(player) : null;
    player.appendTo(stage);
    globalThis.scrppPlayer = {vm, player};
    const options = {enabled: settings.noDebug, warpTimer: false};
    vm.setCompilerOptions(options);
    if (vm.extensionManager?.securityManager) {
        vm.extensionManager.securityManager.canLoadExtensionFromProject = () => Promise.resolve(false);
        installClipExtension(vm);
    }

    const socket = new WebSocket(new URL('socket', location.href).href.replace('http:', 'ws:'));
    let engine, runtime, closed = false;
    function send(message) {
        if (socket.readyState === WebSocket.OPEN) socket.send(JSON.stringify(message));
    }
    function fail(error) {
        showError(error);
        send({event: 'error', body: {message: statusBox.textContent}});
    }
    function dispose() {
        if (closed) return;
        closed = true;
        runtime?.dispose();
        engine?.dispose();
        vm.stopAll();
        vm.quit();
        controls?.close();
        socket.close();
    }

    socket.addEventListener('open', async () => {
        try {
            loading('正在读取作品…');
            const [project, map] = await Promise.all([
                fetchChecked('project.sb3').then(r => r.arrayBuffer()),
                settings.noDebug ? null : fetchChecked('debug.json').then(r => r.json())
            ]);
            loading('正在加载作品与造型…');
            await paint();
            if (closed) return;
            await player.loadProject(project);
            vm.setCompilerOptions(options);
            await Promise.all(Object.values(vm.runtime.renderer?._allSkins || {}).map(waitForSkin));
            if (closed) return;
            runtime = createRuntime(vm,send);
            if (!settings.noDebug) engine = globalThis.ScratchLLVMEngine.create(vm, map, event => {
                if (event.event === 'stopped') {
                    statusBox.textContent = '已暂停';
                    statusBox.hidden = true;
                }
                send(event);
            });
            controls?.ready();
            loading(settings.noDebug ? '正在准备运行…' : '正在连接调试器…');
            await paint();
            if (closed) return;
            vm.start();
            send({event: 'ready'});
            if (settings.noDebug) {
                vm.greenFlag();
                statusBox.textContent = '运行中';
                statusBox.hidden = true;
            }
        } catch (error) { fail(error); }
    });

    const allowed = new Set(['getIRState', 'setIRBreakpoints', 'stepInstruction', 'terminate',
        'setBreakpoints', 'start', 'continue', 'pause', 'next', 'stepIn', 'stepOut',
        'stackTrace', 'scopes', 'variables', 'readMemory', 'evaluate', 'dispose']);
    socket.addEventListener('message', async event => {
        let message;
        try {
            message = JSON.parse(event.data);
            if (runtime?.handle(message)) return;
            if (!engine || !allowed.has(message.method) || typeof engine[message.method] !== 'function')
                throw Error('Unsupported debugger operation');
            send({id: message.id, result: await engine[message.method](...(message.args || []))});
        } catch (error) { send({id: message?.id, error: error.message}); }
    });
    vm.on('PROJECT_RUN_STOP', () => {
        if (settings.noDebug) {
            statusBox.textContent = '已结束';
            send({event: 'scrppRunStopped'});
        }
    });
    stage.addEventListener('pointerdown', () => {
        document.activeElement?.blur();
        window.focus();
        player.audioEngine?.audioContext?.resume();
    });
    const heldKeys = new Set();
    window.addEventListener('keydown', event => heldKeys.add(event.key));
    window.addEventListener('keyup', event => heldKeys.delete(event.key));
    window.addEventListener('blur', () => {
        for (const key of heldKeys) vm.postIOData('keyboard', {key, isDown: false});
        heldKeys.clear();
    });
    window.addEventListener('pagehide', dispose);
    socket.addEventListener('close', () => {
        dispose();
        if (statusBox.dataset.state !== 'error') {
            statusBox.textContent = '会话已结束';
            statusBox.hidden = true;
        }
    });
    socket.addEventListener('error', () => fail(new Error('播放器连接失败')));
}

startPlayer().catch(showError);
