/* Display unmodified TurboWarp screenshots with integer CSS pixel zoom. */
const fs = require('node:fs');
const { resolve } = require('node:path');
const { pathToFileURL } = require('node:url');
const pw = require(process.env.PW || 'playwright-core');

const out = resolve('build/glyph-atlas/2x');
const cases = {
    native: '逐档原生',
    raw: '直接抽样',
    mix: '单张联合优化',
    fit: '双张分组优化',
    phase: '仅调整起点',
    hybrid: '面积滤波'
};
const rows = [
    // em, top, left, cell, count, magnification
    [72, 24, 40, 88, 3, 1],
    [36, 200, 20, 46, 5, 1],
    [24, 338, 0, 32, 4, 2],
    [18, 434, 0, 24, 4, 3],
    [12, 530, 0, 16, 4, 4],
    [9, 610, 18, 14, 3, 6]
];
const markup = `<!doctype html><html lang="zh-CN"><meta charset="utf-8">
<title>整数倍字图抽样对比</title>
<style>
*{box-sizing:border-box}body{margin:0;color:#123e44;background:#fff;font:15px "Microsoft YaHei",sans-serif}
main{width:1280px;padding:22px 18px;margin:auto}
header,section{display:flex;align-items:baseline;justify-content:space-between}
header{padding:0 6px 18px}b{font-size:22px}small{color:#526f73;font-size:14px}
table{table-layout:fixed;width:100%;border-spacing:0}
th,td{text-align:center;border-bottom:1px solid #d7e1e0;padding:9px 0}
th{background:#edf5f3;font-weight:600;font-size:16px}th:first-child{width:72px}
td+td,th+th{border-left:1px solid #d7e1e0}
div{margin:auto;overflow:hidden;position:relative}
img{image-rendering:pixelated;position:absolute;max-width:none}
select{border:0;font:inherit;color:inherit;background:none}
span{font-size:13px;color:#648085}
section{padding:16px 6px 0}a{color:#167267}
</style><main>
<header><b>整数倍抽样 · 同字对照</b><small>TurboWarp 编译模式　/　画笔 960 × 720　/　小字号按整数倍放大</small></header>
<table><thead><tr><th>像素</th>${Object.keys(cases).slice(0,4).map((v,i) =>
    '<th><select aria-label="方案 '+(i+1)+'" onchange="choose('+i+',this.value)">'+
    Object.entries(cases).map(([key,text])=>'<option value="'+key+'" '+(v===key?'selected':'')+'>'+text+'</option>').join('')+'</select></th>').join('')}</tr></thead>
<tbody>${rows.map(([p,y,x,s,n,z])=>'<tr><td>'+p+'<br><span>×'+z+'</span></td>'+
    Object.keys(cases).slice(0,4).map((v,i)=>'<td><div style="width:'+s*n*z+'px;height:'+s*z+'px"><img class="c'+i+'" alt="'+p+' px" src="stride-'+v+'.png" style="width:'+960*z+'px;left:-'+x*z+'px;top:-'+y*z+'px"></div></td>').join('')+'</tr>').join('')}</tbody>
</table>
<section><small>查看完整截图</small>${Object.entries(cases).map(([key,label])=>'<a href="stride-'+key+'.png">'+label+'</a>').join('')}</section>
</main><script>
function choose(i,value){document.querySelectorAll('.c'+i).forEach(img=>img.src='stride-'+value+'.png')}
</script></html>`;
(async () => {
    const file = resolve(out, 'stride.html');
    fs.writeFileSync(file, markup);
    const browser = await pw.chromium.launch({channel:'msedge'});
    try {
        const page = await browser.newPage({viewport:{width:1280,height:640}});
        await page.goto(pathToFileURL(file).href);
        await page.evaluate(()=>Promise.all([...document.images].map(i=>i.decode())));
        await page.locator('main').screenshot({path:resolve(out, 'stride-comparison.png')});
        await page.locator('select').nth(1).selectOption('phase');
        await page.evaluate(()=>Promise.all([...document.images].map(i=>i.decode())));
    } finally {
        await browser.close();
    }
})().catch(e=>{console.error(e);process.exitCode=1});
