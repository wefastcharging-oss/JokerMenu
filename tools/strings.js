// Lists the menu's English texts (the keys of the lang files) into lang/_keys.txt.
const fs = require('fs'), path = require('path');
const root = path.join(__dirname, '..');
const files = ['src/main.cpp', 'src/ui/menu.cpp', 'src/features/features.cpp'];
const skip = new Set(['JOKER', 'J', 'en', 'ar', 'places', 'menu.', 'Segoe UI', 'Bahnschrift']);
const keys = new Set();
for (const f of files) {
  const src = fs.readFileSync(path.join(root, f), 'utf8');
  // texts handed to the menu: T("..."), toast("..."), builders' label/desc, choice names, page titles, theme names
  const re = /(?:\bT|toast|action|vehicleAction|toggle|choice|number|link|info|separator)\(\s*"((?:[^"\\]|\\.)*)"(?:\s*,\s*"((?:[^"\\]|\\.)*)")?|\{\s*"([A-Z][^"]*)",\s*0x|"([^"\\]*)"(?=[^"\n]*[,}]\s*(?:\n|\}))/g;
  let m;
  while ((m = re.exec(src))) for (const s of [m[1], m[2], m[3]]) if (s && /[A-Za-z]/.test(s) && !skip.has(s)) keys.add(s);
  // texts picked by a condition: T(x ? "a" : "b"), toast(x ? "a" : "b"), and the card's rows
  for (const m2 of src.matchAll(/(?:\bT|toast)\([^;"]*\?\s*"([^"]+)"\s*:\s*"([^"]+)"/g)) keys.add(m2[1]), keys.add(m2[2]);
  for (const m2 of src.matchAll(/\brow\([^"\n]*"([^"]+)"/g)) keys.add(m2[1]);
  // the names in choice lists and the themes
  for (const block of src.match(/\{(\s*"[^"]*",?\s*)+\}/g) || [])
    for (const s of block.match(/"([^"]*)"/g)) { const t = s.slice(1, -1); if (/[A-Za-z]/.test(t) && !/^(am_|sunny|fog|hurricane|highpressure)/.test(t)) keys.add(t); }
}
for (const t of ['Press a key for: {}', 'Hotkey set: {}', 'Pinned: {}', 'Unpinned: {}', 'Cruising', 'Press a key · Esc: cancel · Delete: remove', 'Arrows: move · Enter: select · Shift+Enter: hotkey · Backspace: back', 'Pocket cash', 'Moon jump on', 'Moon jump off', 'Speed', 'Vehicle speed', 'Royal purple', 'Gold', 'Ocean', 'Crimson', 'Emerald', 'Sunset', 'Ice', 'Vice']) keys.add(t);
const list = [...keys].filter(k => !/^(km\/h|mph|\d+ km\/h|F\d+|Num \*|Insert|x[\d.]+|\d+%|%|.*\.ini|.*\\.*)$/.test(k));
fs.writeFileSync(path.join(root, 'lang/_keys.txt'), list.join('\n') + '\n');
console.log(list.length);
