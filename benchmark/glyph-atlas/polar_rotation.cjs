const fs = require('fs');
const pw = require(process.env.PW || 'playwright-core');

// Cache the software shader's rotation for the positive quadrant.
// Other backends are checked separately against the packaged project.
(async () => {
    const browser = await pw.chromium.launch({channel:'msedge',
        args:['--use-angle=swiftshader','--enable-unsafe-swiftshader']});
    try {
        const page = await browser.newPage();
        const result = await page.evaluate(() => {
            const canvas = document.createElement('canvas');
            canvas.width = 512;
            canvas.height = 1441;
            const gl = canvas.getContext('webgl',{antialias:false});
            const program = gl.createProgram();
            function shader(type,source) {
                const obj = gl.createShader(type);
                gl.shaderSource(obj,source);
                gl.compileShader(obj);
                if (!gl.getShaderParameter(obj,gl.COMPILE_STATUS)) throw Error(gl.getShaderInfoLog(obj));
                gl.attachShader(program,obj);
            }
            shader(gl.VERTEX_SHADER,'attribute vec2 pos; void main(){gl_Position=vec4(pos,0.,1.);}');
            shader(gl.FRAGMENT_SHADER,`precision mediump float;
                uniform float angle;
                void main(){
                    float i = floor(gl_FragCoord.x/2.);
                    vec2 o = (vec2(mod(i,16.),floor(i/16.))+.5)/26.;
                    float w = max(1.-length(o)/.5,0.);
                    float a = angle*w*w;
                    vec2 p = mat2(cos(a),-sin(a),sin(a),cos(a))*o+.5;
                    float t = floor((mod(gl_FragCoord.x,2.)<1. ? p.x : p.y)*8388608.);
                    gl_FragColor = vec4(floor(t/65536.),mod(floor(t/256.),256.),mod(t,256.),255.)/255.;
                }`);
            gl.linkProgram(program);
            gl.useProgram(program);
            const buf = gl.createBuffer();
            gl.bindBuffer(gl.ARRAY_BUFFER,buf);
            gl.bufferData(gl.ARRAY_BUFFER,new Float32Array([-1,-1,3,-1,-1,3]),gl.STATIC_DRAW);
            const p = gl.getAttribLocation(program,'pos');
            gl.enableVertexAttribArray(p);
            gl.vertexAttribPointer(p,2,gl.FLOAT,false,0,0);
            const angle = gl.getUniformLocation(program,'angle');
            gl.disable(gl.DITHER);
            for (let w=-720;w<=720;w++){
                gl.viewport(0,w+720,512,1);
                gl.uniform1f(angle,-w*Math.PI/180);
                gl.drawArrays(gl.TRIANGLES,0,3);
            }
            const bytes = new Uint8Array(1441*512*4);
            gl.readPixels(0,0,512,1441,gl.RGBA,gl.UNSIGNED_BYTE,bytes);
            if (gl.getError()) throw Error('WebGL readback failed');
            let str = '';
            for(let i=0;i<bytes.length;i+=16384)str+=String.fromCharCode(...bytes.subarray(i,i+16384));
            return btoa(str);
        });
        fs.mkdirSync('build/glyph-atlas/polar',{recursive:true});
        fs.writeFileSync('build/glyph-atlas/polar/rotation.bin',Buffer.from(result,'base64'));
    } finally { await browser.close(); }
})().catch(e=>{console.error(e);process.exitCode=1});
