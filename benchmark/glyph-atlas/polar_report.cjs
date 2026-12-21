const fs=require('fs'),pw=require(process.env.PW||'playwright-core');
const root='build/glyph-atlas/2x/';
const html=`<!doctype html><meta charset="utf-8"><title>思源黑体 · 图章对比</title><style>
body{font:14px "Microsoft YaHei";color:#163e43;background:white;margin:22px}
h1{font-size:20px;margin:0 0 4px}
p{color:#537674;margin:0 0 14px}
section{display:flex;align-items:center;height:89px;border-top:1px solid #dce9e7;gap:12px}
b{display:block;font-size:16px;width:104px}span{display:flex;image-rendering:pixelated}
</style><h1>思源黑体 · 一张 18 px 字图覆盖 16 至 20 px</h1>
<p>TurboWarp 2× 画笔截图　　左侧为实际像素，右侧为 3 倍近看。原生档由同一字体轮廓单独生成。</p>`+
[[16,true],[16,false],[18,false],[20,false],[20,true]].map(([p,native])=>{
 const url='polar-'+(native?'native':'4096')+'-'+p+'.png';
 const label=native?p+' 原生':p===18?'18 原尺寸':'18 → '+p;
 return '<section><b>'+label+'</b>'+[1,3].map(s=>'<span>'+[0,137,274,411,548,685,822,45,233,355].map(j=>
    '<i style="width:'+24*s+'px;height:'+24*s+'px;background:url('+url+') -'+24*(j%40)*s+'px -'+(72+24*Math.floor(j/40))*s+'px / '+s*960+'px '+s*720+'px no-repeat"></i>').join('')+'</span>').join('')+'</section>';
}).join('');
fs.writeFileSync(root+'polar.html',html);
(async()=>{
 const browser=await pw.chromium.launch({channel:'msedge'});
 try{
  const page=await browser.newPage({viewport:{width:1140,height:554}});
  await page.goto(require('url').pathToFileURL(root+'polar.html').href);
  await page.screenshot({path:root+'polar.png'});
 }finally{await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1});
