// Merges new translations into lang/<code>.txt and rewrites every file in the order of lang/_keys.txt.
//   node tools/merge_langs.js <dir>
// <dir> holds <code>.txt files ("English = translation" lines) and/or <code>.lines files (one translation per line,
// in the order of the English keys of the first .txt file there). Prints what is still missing per language.
const fs = require('fs'), path = require('path');
const root = path.join(__dirname, '..');
const keys = fs.readFileSync(path.join(root, 'lang/_keys.txt'), 'utf8').split(/\r?\n/).filter(Boolean);
const dir = process.argv[2];
const parse = t => { const m = new Map(); let name = '';
  for (const l of t.split(/\r?\n/)) { if (l.startsWith('language:')) name = l.slice(9).trim(); else if (l && l[0] !== '#') { const i = l.indexOf(' = '); if (i > 0) m.set(l.slice(0, i), l.slice(i + 3)); } }
  return { m, name }; };
const holes = s => (s.match(/\{\}/g) || []).length;
let order = null;
const add = {};
if (dir) for (const f of fs.readdirSync(dir).sort((a, b) => a.endsWith('.txt') ? -1 : 1)) {
  const code = f.replace(/\.(txt|lines)$/, ''), t = fs.readFileSync(path.join(dir, f), 'utf8');
  if (f.endsWith('.txt')) { const p = parse(t).m; add[code] = p; if (!order) order = [...p.keys()]; }
  else if (f.endsWith('.lines')) { const lines = t.split(/\r?\n/).filter(Boolean);
    if (lines.length !== order.length) { console.error(f, 'has', lines.length, 'lines, expected', order.length); process.exit(1); }
    add[code] = new Map(order.map((k, i) => [k, lines[i]])); }
}
for (const f of fs.readdirSync(path.join(root, 'lang'))) {
  if (!f.endsWith('.txt') || f.startsWith('_')) continue;
  const code = f.slice(0, -4), file = path.join(root, 'lang', f);
  const { m, name } = parse(fs.readFileSync(file, 'utf8'));
  for (const [k, v] of add[code] || []) m.set(k, v);
  const out = ['language: ' + name, '# JokerMenu - ' + code + '. Each line: English = translation'];
  const missing = [], bad = [];
  for (const k of keys) { if (!m.has(k)) { missing.push(k); continue; } if (holes(k) !== holes(m.get(k))) bad.push(k); out.push(k + ' = ' + m.get(k)); }
  fs.writeFileSync(file, out.join('\n') + '\n');
  console.log(code.padEnd(3), 'missing', missing.length, 'bad holes', bad.length, missing.slice(0, 3).join(' | '), bad.join(' | '));
}
