const fs=require('fs');
const pw=require(process.env.PW||'playwright-core');
const root='build/image-stamp/';
(async()=>{
    const browser=await pw.chromium.launch({channel:'msedge'});
    try {
        const page=await browser.newPage({viewport:{width:1180,height:624}});
        const columns=[
            ['preset','2∶1 预设','1 次图章'],
            ['pair','每张两行','80 次图章'],
            ['rows','每张十六行','80 次图章'],
            ['mosaic','马赛克','1 次图章'],
            ['far','偏心鱼眼','1 次图章']
        ];
        await page.setContent(`<meta charset="UTF-8"><style>
            *{box-sizing:border-box}body{margin:0;padding:26px 28px;background:#f2f5f9;font-family:'Microsoft YaHei',sans-serif;color:#13273c}
            h1{font-size:24px;margin:0 0 5px}p{color:#4b6075;font-size:15px;margin:0 0 19px}
            section{display:grid;grid-template-columns:repeat(5,1fr);gap:11px}
            article{border:1px solid #dbe4ee;border-radius:10px;background:white;padding:12px 0 10px;text-align:center}
            h2{font-size:17px;margin:0 0 4px}small{color:#4b6075;font-size:13px}
            canvas{display:block;margin:auto}h3{font-size:15px;margin:15px 0 7px;font-weight:600;color:#33506d}
            footer{font-size:14px;margin-top:16px;color:#4b6075}
        </style><h1>非等比缩放 · 64 × 64 → 160 × 80</h1>
        <p>TurboWarp 编译模式 · 画笔倍率 2× · 虚线框为目标范围 · 棋盘格显示透明度</p>
        <section></section><footer>每张图下方是左上角的 3 倍放大图。所有列使用同一张 RGBA 测试图，右下空白为实际读回结果。</footer>`);
        const data=columns.map(([method,title,label])=>({title,label,buf:['gpu','sw'].map(device=>
            fs.readFileSync(root+device+'-2/'+method+'-0.bin').toString('base64'))}));
        await page.evaluate(data=>{
            for(const {title,label,buf} of data){
                const el=document.createElement('article');
                el.innerHTML='<h2>'+title+'</h2><small>'+label+'</small>';
                document.querySelector('section').append(el);
                for(let j=0;j<2;j++){
                    const heading=document.createElement('h3');
                    heading.textContent=j?'SwiftShader':'RTX 5070 Ti';
                    el.append(heading);
                    const bytes=Uint8Array.from(atob(buf[j]),c=>c.charCodeAt(0));
                    const canvas=document.createElement('canvas');
                    canvas.width=204;canvas.height=182;
                    el.append(canvas);
                    const ctx=canvas.getContext('2d');
                    const img=ctx.createImageData(204,182);
                    for(let y=0;y<182;y++)for(let x=0;x<204;x++){
                        const zoom=y>=108;
                        const i=zoom?95+Math.floor(x/3):x+78;
                        const k=zoom?75+Math.floor((y-108)/3):y+70;
                        const a=(k*360+i)*4, b=(y*204+x)*4;
                        const bg=y>=100&&!zoom?255:((Math.floor(x/8)+Math.floor(y/8))%2?235:251);
                        for(let c=0;c<3;c++)img.data[b+c]=bytes[a+c]+bg*(1-bytes[a+3]/255);
                        img.data[b+3]=255;
                    }
                    ctx.putImageData(img,0,0);
                    ctx.strokeStyle='#d04032';ctx.setLineDash([4,3]);
                    ctx.strokeRect(21.5,9.5,161,81);
                }
            }
        },data);
        await page.screenshot({path:root+'comparison.png',fullPage:true});
    } finally {await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1});
