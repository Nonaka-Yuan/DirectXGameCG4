// ゲームの作り方の手引き（docs/guide/*.md）から、ブラウザで読む HTML（docs/guide/html/）を作る。
//
//   node project/tools/guide/build.mjs
//
// - 正は Markdown。HTML は毎回まるごと作り直す（直接書き換えない）。
// - 付録「部品の一覧」（15_components.md）は ECS/EditorLabels.cpp の表から作る（エディタの欄の名前・説明と同じ物が出る）。
// - エディタのメニュー Help が読む目次（html/toc.json）も書く。
// - 使う Markdown は手引きに要る分だけ（見出し・段落・箇条書き・番号付き・表・コード・引用・太字・コード・リンク）。npm の物は使わない。
import fs from 'fs';
import path from 'path';
import { fileURLToPath } from 'url';

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, '../../..');
const guideDir = path.join(repo, 'docs/guide');
const outDir = path.join(guideDir, 'html');
const labelsPath = path.join(repo, 'project/EwanEngine/ECS/EditorLabels.cpp');

// ---------------- 付録: 部品の一覧（EditorLabels.cpp から） ----------------
function buildComponentsChapter() {
  const source = fs.readFileSync(labelsPath, 'utf8');
  const entry = /\{\s*"([A-Za-z0-9]+)",\s*"([A-Za-z0-9]+)",\s*\{\s*"((?:[^"\\]|\\.)*)",\s*"((?:[^"\\]|\\.)*)"\s*\}\s*\}/g;
  const byComponent = new Map();
  for (const m of source.matchAll(entry)) {
    const [, component, key, label, help] = m;
    if (!byComponent.has(component)) byComponent.set(component, []);
    byComponent.get(component).push({ key, label, help: help.replace(/\\n/g, ' ').replace(/\\"/g, '"') });
  }
  const lines = [
    '# 付録 部品の一覧',
    '',
    '<!-- このファイルは project/tools/guide/build.mjs が ECS/EditorLabels.cpp から作る。直接書き換えない（表を直してから作り直す） -->',
    '',
    'エンジンが持っている部品と、JSON のキー・エディタに出る名前・説明。C# の部品（Sandbox の `scripts/`）は、public なフィールドの名前がそのままキーになる。',
    'エディタでは、欄の名前にマウスを乗せると同じ説明と JSON のキーが出る。',
    '',
  ];
  for (const [component, rows] of byComponent) {
    lines.push(`## ${component}`, '', '| キー | 名前 | 説明 |', '|---|---|---|');
    for (const r of rows) { lines.push(`| \`${r.key}\` | ${r.label} | ${r.help.replace(/\|/g, '\\|')} |`); }
    lines.push('');
  }
  fs.writeFileSync(path.join(guideDir, '15_components.md'), lines.join('\n'), 'utf8');
}

// ---------------- Markdown → HTML（手引きに要る分だけ） ----------------
const escape = (s) => s.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');

function inline(text) {
  // コードの中は触らないよう、先に切り出す
  const codes = [];
  let s = text.replace(/`([^`]+)`/g, (_, c) => { codes.push(c); return `\u0000${codes.length - 1}\u0000`; });
  s = escape(s);
  s = s.replace(/\*\*([^*]+)\*\*/g, '<strong>$1</strong>');
  s = s.replace(/\[([^\]]+)\]\(([^)]+)\)/g, (_, label, href) => {
    const target = href.replace(/\.md(#.*)?$/, (m0, hash) => '.html' + (hash || '')).replace(/^README\.html$/, 'index.html');
    return `<a href="${target}">${label}</a>`;
  });
  return s.replace(/\u0000(\d+)\u0000/g, (_, i) => `<code>${escape(codes[Number(i)])}</code>`);
}

function splitRow(line) {
  const cells = [];
  let cur = '';
  const body = line.trim().replace(/^\|/, '').replace(/\|$/, '');
  for (let i = 0; i < body.length; i++) {
    if (body[i] === '\\' && body[i + 1] === '|') { cur += '|'; i++; continue; }
    if (body[i] === '|') { cells.push(cur.trim()); cur = ''; continue; }
    cur += body[i];
  }
  cells.push(cur.trim());
  return cells;
}

function markdownToHtml(md) {
  const lines = md.replace(/\r\n/g, '\n').split('\n');
  const out = [];
  const headings = [];
  let i = 0;
  let para = [];
  const flushPara = () => { if (para.length) { out.push(`<p>${inline(para.join(' '))}</p>`); para = []; } };

  while (i < lines.length) {
    const line = lines[i];
    if (/^<!--.*-->$/.test(line.trim())) { i++; continue; }
    const fence = line.match(/^```(\w*)/);
    if (fence) {
      flushPara();
      const code = [];
      i++;
      while (i < lines.length && !lines[i].startsWith('```')) { code.push(lines[i]); i++; }
      i++;
      out.push(`<pre><code class="lang-${fence[1] || 'text'}">${escape(code.join('\n'))}</code></pre>`);
      continue;
    }
    const h = line.match(/^(#{1,4})\s+(.*)$/);
    if (h) {
      flushPara();
      const level = h[1].length;
      const id = `h${headings.length}`;
      headings.push({ level, text: h[2], id });
      out.push(`<h${level} id="${id}">${inline(h[2])}</h${level}>`);
      i++;
      continue;
    }
    if (line.trim().startsWith('|') && i + 1 < lines.length && /^\s*\|[\s:|-]+\|\s*$/.test(lines[i + 1])) {
      flushPara();
      const head = splitRow(line);
      i += 2;
      const rows = [];
      while (i < lines.length && lines[i].trim().startsWith('|')) { rows.push(splitRow(lines[i])); i++; }
      out.push('<div class="table"><table><thead><tr>' + head.map((c) => `<th>${inline(c)}</th>`).join('') + '</tr></thead><tbody>' +
        rows.map((r) => '<tr>' + r.map((c) => `<td>${inline(c)}</td>`).join('') + '</tr>').join('') + '</tbody></table></div>');
      continue;
    }
    if (/^>\s?/.test(line)) {
      flushPara();
      const quote = [];
      while (i < lines.length && /^>\s?/.test(lines[i])) { quote.push(lines[i].replace(/^>\s?/, '')); i++; }
      out.push(`<blockquote>${inline(quote.join(' '))}</blockquote>`);
      continue;
    }
    if (/^(\s*)([-*]|\d+\.)\s+/.test(line)) {
      flushPara();
      // 箇条書き（字下げで1段まで入れ子）
      const items = [];
      while (i < lines.length && (/^(\s*)([-*]|\d+\.)\s+/.test(lines[i]) || (/^\s{2,}\S/.test(lines[i]) && items.length))) {
        const m = lines[i].match(/^(\s*)([-*]|\d+\.)\s+(.*)$/);
        if (m) {
          items.push({ indent: m[1].length, ordered: /\d/.test(m[2]), text: m[3] });
        } else {
          items[items.length - 1].text += ' ' + lines[i].trim();
        }
        i++;
      }
      const render = (list, start) => {
        const base = list[start].indent;
        const tag = list[start].ordered ? 'ol' : 'ul';
        let html = `<${tag}>`;
        let k = start;
        while (k < list.length && list[k].indent >= base) {
          if (list[k].indent > base) { break; }
          html += `<li>${inline(list[k].text)}`;
          k++;
          if (k < list.length && list[k].indent > base) {
            const [inner, next] = render(list, k);
            html += inner;
            k = next;
          }
          html += '</li>';
        }
        return [html + `</${tag}>`, k];
      };
      let k = 0;
      while (k < items.length) { const [html, next] = render(items, k); out.push(html); k = next; }
      continue;
    }
    if (line.trim() === '') { flushPara(); i++; continue; }
    para.push(line.trim());
    i++;
  }
  flushPara();
  return { html: out.join('\n'), headings };
}

// ---------------- ページ ----------------
const style = `
:root { --bg:#f7f7f5; --panel:#ffffff; --text:#1f2328; --muted:#5b636e; --line:#d9dce1; --accent:#2f6fde; --code-bg:#eef1f5; --side:#eceef1; }
@media (prefers-color-scheme: dark) { :root { --bg:#16181c; --panel:#1d2026; --text:#e6e8eb; --muted:#9aa3ae; --line:#30353d; --accent:#6ea2ff; --code-bg:#262a31; --side:#1a1d22; } }
* { box-sizing: border-box; }
body { margin:0; background:var(--bg); color:var(--text); font: 15px/1.75 "Noto Sans JP","Yu Gothic UI","Meiryo",sans-serif; }
.layout { display:flex; min-height:100vh; }
nav { width:260px; flex:none; background:var(--side); border-right:1px solid var(--line); padding:20px 14px; position:sticky; top:0; height:100vh; overflow:auto; }
nav .title { font-weight:700; margin:0 0 12px 6px; }
nav a { display:block; padding:5px 8px; border-radius:6px; color:var(--text); text-decoration:none; font-size:14px; }
nav a:hover { background:var(--panel); }
nav a.current { background:var(--accent); color:#fff; }
main { flex:1; min-width:0; padding:32px 40px 80px; max-width:980px; }
h1 { font-size:28px; margin:0 0 18px; border-bottom:1px solid var(--line); padding-bottom:10px; }
h2 { font-size:21px; margin:34px 0 12px; }
h3 { font-size:17px; margin:24px 0 8px; }
a { color:var(--accent); }
code { font-family:"Cascadia Code","Consolas",monospace; font-size:13px; background:var(--code-bg); padding:1px 5px; border-radius:4px; }
pre { background:var(--code-bg); padding:14px 16px; border-radius:8px; overflow:auto; line-height:1.5; }
pre code { background:none; padding:0; }
.table { overflow-x:auto; margin:12px 0; }
table { border-collapse:collapse; background:var(--panel); }
th, td { border:1px solid var(--line); padding:6px 10px; vertical-align:top; text-align:left; }
th { background:var(--code-bg); }
blockquote { margin:12px 0; padding:8px 14px; border-left:4px solid var(--accent); background:var(--panel); color:var(--muted); }
.toc { font-size:13px; color:var(--muted); margin:-6px 0 20px; }
.toc a { margin-right:12px; }
.pager { display:flex; justify-content:space-between; margin-top:48px; border-top:1px solid var(--line); padding-top:14px; }
@media (max-width: 760px) { .layout { display:block; } nav { position:static; width:auto; height:auto; } main { padding:20px 16px 60px; } }
`;

function page(title, nav, body, toc, prev, next) {
  return `<!doctype html>
<html lang="ja"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>${escape(title)} - EwanEngine ゲームの作り方</title><style>${style}</style></head>
<body><div class="layout"><nav><div class="title">EwanEngine ゲームの作り方</div>${nav}</nav>
<main>${toc}${body}<div class="pager"><span>${prev}</span><span>${next}</span></div></main></div></body></html>
`;
}

// ---------------- 実行 ----------------
buildComponentsChapter();
fs.mkdirSync(outDir, { recursive: true });
const files = fs.readdirSync(guideDir).filter((f) => f.endsWith('.md')).sort((a, b) => (a === 'README.md' ? -1 : b === 'README.md' ? 1 : a.localeCompare(b)));
const chapters = files.map((file) => {
  const md = fs.readFileSync(path.join(guideDir, file), 'utf8');
  const { html, headings } = markdownToHtml(md);
  const title = (headings.find((h) => h.level === 1) || { text: file }).text;
  const out = file === 'README.md' ? 'index.html' : file.replace(/\.md$/, '.html');
  return { file, out, title, html, headings };
});
for (const [n, c] of chapters.entries()) {
  const nav = chapters.map((x) => `<a href="${x.out}"${x === c ? ' class="current"' : ''}>${escape(x.file === 'README.md' ? 'はじめに・目次' : x.title)}</a>`).join('');
  const sub = c.headings.filter((h) => h.level === 2);
  const toc = sub.length > 2 && c.file !== 'README.md' ? `<div class="toc">${sub.map((h) => `<a href="#${h.id}">${escape(h.text.replace(/`/g, ''))}</a>`).join('')}</div>` : '';
  const prev = n > 0 ? `<a href="${chapters[n - 1].out}">← ${escape(chapters[n - 1].title)}</a>` : '';
  const next = n + 1 < chapters.length ? `<a href="${chapters[n + 1].out}">${escape(chapters[n + 1].title)} →</a>` : '';
  // 目次（toc）は本文の見出しの直後に置きたいので、最初の h1 の後ろへ
  const body = toc ? c.html.replace(/(<\/h1>)/, `$1${toc}`) : c.html;
  fs.writeFileSync(path.join(outDir, c.out), page(c.title, nav, body, '', prev, next), 'utf8');
}
// エディタのメニュー Help が読む目次（ImGui のメニューに出す名前と、開くファイル）
const toc = chapters.map((c) => ({ title: c.file === 'README.md' ? 'はじめに・目次' : c.title, file: c.out }));
fs.writeFileSync(path.join(outDir, 'toc.json'), JSON.stringify({ chapters: toc }, null, 2) + '\n', 'utf8');
console.log(`wrote ${chapters.length} pages to ${path.relative(repo, outDir)}`);
