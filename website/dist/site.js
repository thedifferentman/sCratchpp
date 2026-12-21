'use strict';

const descriptions = {
  console: ['交互', '标准流 控制台', '画笔控制台，支持行输入和历史滚屏。', '可接入 std::cin 和 std::cout，支持光标局部擦除。标准流需要目标 SDK ABI 2。'],
  events: ['交互', '事件', '监听键盘和滚轮事件，分派回调。', '在主执行上下文中处理事件队列，可独立接入按键和滚轮输入。'],
  nuklear: ['交互', 'GUI 即时模式 界面 控件 鼠标 Shapes', '用 Shapes 绘制按钮、复选框、滑块和中文标签。', '基于 Nuklear 4.13.4，需 scrate 0.2.5 或更高版本。引入 <nuklear/nuklear.hpp>，自动安装 Shapes。首次使用默认字体先运行 python -m scrate_shapes.fetch_fonts。支持自定义绘制和鼠标左键，暂不支持键盘输入。图集子图和九宫格需将 clipping 改为 "turbowarp"。'],
  pte: ['绘图', '字库', '画笔字库，内置 44,025 个字形。', '优先使用 Consolas 和微软雅黑字形，缺字由原字库补齐。来源见包内 resources/SOURCE.json。'],
  shapes: ['绘图', '图形与文字', '在独立 SB3 中绘制几何图形、透明填充、文字和图片。', '使用 <shapes/shapes.hpp>，需 scrate 0.2.5 或更高版本。支持路径描边、扇形和图片源区域。默认跳过越界图元。需要截取子图时，在 [shapes] 中设置 clipping = "turbowarp"。低精度设备可在 [shapes.font] 中设置 mode = "compat"。'],
  triangle: ['绘图', '三角形', '快速填充三角形，支持整数与定点坐标。', '使用 C1 八层填充算法。组合两个三角形即可绘制矩形。'],
  var: ['数值', '原生数值', '单槽原生数值，支持小数与数组。', '通过 <var.hpp> 使用 scratch::var，支持原生算术和 vector。请使用对象复制，避免按字节序列化。']
};
const $ = selector => document.querySelector(selector);
const names = Object.keys(catalog);
const query = $('#query');
const versions = $('#versions');
const panel = $('#details');
const list = $('#list');
const guide = $('#guide');
const tabs = [...document.querySelectorAll('[data-group]')];
let category = '';
let active, release, toastTimer;

function size(bytes) {
  return bytes >= 1048576 ? (bytes / 1048576).toFixed(2) + ' MiB' : (bytes / 1024).toFixed(1) + ' KiB';
}

function icon(id) {
  return '<svg aria-hidden="true"><use href="#' + id + '"/></svg>';
}

function select(name, version, remember = false) {
  active = name;
  panel.hidden = !name;
  if (!name) return;
  const items = catalog[name];
  release = items.find(item => item.version === version) || items[0];
  versions.replaceChildren(...items.map(item => new Option('v' + item.version, item.version)));
  versions.value = release.version;
  versions.disabled = items.length === 1;
  for (const row of list.children) row.setAttribute('aria-pressed', row.dataset.name === name);
  $('#selected').textContent = name;
  $('#description').textContent = release === items[0] ? descriptions[name]?.[3] || '源码包，详细接口见包内文档。'
    : '这是历史版本。接口及依赖可能与最新版不同，请参考该版本的源码和说明。';
  $('#config').innerHTML = '<span>[dependencies]</span>\n' + name + ' = <b>"' + release.version + '"</b>';
  if (release === items[0] && ['nuklear', 'shapes'].includes(name)) $('#config').append('\n\n[shapes]\nclipping = "discard"');
  if (name === 'nuklear') $('#config').append('\n\n[shapes.font]\ncharset = "gb2312"');
  $('#example').textContent = $('#config').textContent;
  const deps = Object.entries(release.dependencies);
  $('#deps').replaceChildren(...deps.map(([dep, v]) => {
    const link = document.createElement('a');
    link.href = '#package-' + dep + '@' + v;
    link.textContent = dep;
    link.title = dep + ' ' + v;
    return link;
  }));
  if (!deps.length) $('#deps').textContent = '无';
  $('#zip').href = release.url;
  $('#size').textContent = size(release.size);
  $('#index').href = 'index/' + name + '/' + release.version + '.json';
  $('#index').textContent = name + ' / ' + release.version + '.json ↗';
  $('#hash').textContent = release.sha256;
  if (remember) history.replaceState(null, '', '#package-' + name + '@' + release.version);
}

function render(preferred = active, version = release?.version) {
  const term = query.value.toLowerCase().trim();
  const results = names.filter(name => {
    const fields = descriptions[name] || [];
    return (!category || category === fields[0]) && [name, ...fields].join(' ').toLowerCase().includes(term);
  });
  if ($('#sort').value === 'size') results.sort((a, b) => catalog[a][0].size - catalog[b][0].size);
  $('#count').textContent = names.length;
  $('.empty').hidden = results.length > 0;
  tabs.forEach(tab => tab.setAttribute('aria-pressed', tab.dataset.group === category));
  list.replaceChildren(...results.map(name => {
    const [group, , summary] = descriptions[name] || ['', '', '点击查看安装方式及版本。'];
    const item = catalog[name][0];
    const row = document.createElement('button');
    row.dataset.name = name;
    row.className = 'package';
    row.setAttribute('aria-controls', 'details');
    row.innerHTML = '<span class="glyph">' + icon(group ? name : 'cube') + '</span>' +
      '<span class="info"><span class="title"><strong>' + name + '</strong><code>v' + item.version +
      '</code></span><span class="summary">' + summary + '</span></span>' +
      '<span class="weight">' + size(item.size) + '</span>' + icon('next');
    row.addEventListener('click', () => {
      select(name, item.version, true);
      if (matchMedia('(max-width: 820px)').matches) panel.scrollIntoView({block:'start'});
    });
    return row;
  }));
  if (results.includes(preferred)) select(preferred, version);
  else select(results[0]);
}

function reset() {
  query.value = category = '';
  render();
}

function navigate() {
  const match = /^#package-([^@]+)(?:@([\d.]+))?$/.exec(location.hash);
  if (match && names.includes(match[1])) {
    query.value = category = '';
    render(match[1], match[2] || catalog[match[1]][0].version);
    if (matchMedia('(max-width: 820px)').matches) panel.scrollIntoView();
  }
}

function feedback(text) {
  clearTimeout(toastTimer);
  $('#toast').textContent = text;
  toastTimer = setTimeout(() => $('#toast').textContent = '', 2200);
}

async function copy(id) {
  const node = document.getElementById(id);
  try {
    await navigator.clipboard.writeText(node.textContent);
  } catch {
    const selection = getSelection();
    selection.selectAllChildren(node);
    try {
      if (!document.execCommand('copy')) throw Error();
      selection.removeAllRanges();
    } catch {
      feedback('已选中文本，请手动复制');
      return;
    }
  }
  feedback('已复制到剪贴板');
}

tabs.forEach(tab => tab.addEventListener('click', () => {
  category = tab.dataset.group;
  render();
}));
query.addEventListener('input', () => render());
$('#sort').addEventListener('change', () => render());
$('#reset').addEventListener('click', reset);
versions.addEventListener('change', () => select(active, versions.value, true));
document.querySelectorAll('[data-copy]').forEach(button => button.addEventListener('click', () => copy(button.dataset.copy)));
document.querySelectorAll('[data-guide]').forEach(button => button.addEventListener('click', () => guide.showModal()));
document.addEventListener('keydown', event => {
  if (event.key === '/' && !event.altKey && !event.ctrlKey && !event.metaKey && !guide.open && event.target !== query) {
    event.preventDefault();
    query.focus();
  }
});
window.addEventListener('hashchange', navigate);
render();
navigate();
