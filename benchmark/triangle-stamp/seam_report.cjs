const fs = require('fs');
const pw = require(process.env.PW || 'playwright-core');
const root = 'build/stamp/seams/results/';
(async()=>{
    const browser=await pw.chromium.launch({channel:'msedge'});
    try {
        const page=await browser.newPage({viewport:{width:1312,height:793}});
        await page.setContent(`<meta charset="utf-8"><style>
            body{margin:0; padding:24px 28px; font-family:"Microsoft YaHei",sans-serif; color:#18334d;background:#f1f5fa}
            h1{font-size:24px;margin:0 0 16px}section{display:flex;gap:16px}
            article{padding:10px;background:white;border-radius:12px;box-shadow:0 1px 4px #142b4f12}
            h2{font-size:18px;margin:4px 0 0 12px}p{font-size:14px;margin:13px 0;color:#3e566d}
            canvas{display:block;} small{margin:6px 12px 10px;display:block;color:#42546b;font-size:14px}
        </style><h1>半透明三角形 · TurboWarp 画笔层实测</h1><section></section>
        <p>上图为原始像素，下图为两个三角形拼接成的矩形，截取共边中央放大 4 倍。画笔倍率 2×，不透明度 128 / 255。</p>`);
        const source=['orig','legs'].map(mode=>[0,1].map(i=>
            fs.readFileSync(root+'gpu2/'+mode+'-color-'+i+'.png').toString('base64')));
        await page.evaluate(async source=>{
            for(const [i,images] of source.entries()){
                const article=document.createElement('article');
                article.innerHTML='<h2>'+['原始图章','网格对齐 + 边缘补偿'][i]+'</h2>';
                document.querySelector('section').append(article);
                for(const [j,data] of images.entries()){
                    const img=new Image();
                    img.src='data:image/png;base64,'+data;
                    await img.decode();
                    const canvas=document.createElement('canvas');
                    canvas.width=600;canvas.height=j?244:352;
                    const ctx=canvas.getContext('2d');
                    ctx.imageSmoothingEnabled=false;
                    if(j){
                        article.insertAdjacentHTML('beforeend','<small>共边局部 · 4×</small>');
                        ctx.drawImage(img,140,158,150,61,0,0,600,244);
                    }else ctx.drawImage(img,18,0,600,352,0,0,600,352);
                    article.append(canvas);
                }
            }
        },source);
        await page.screenshot({path:root+'compare.png',fullPage:true});
    }finally{await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1});
