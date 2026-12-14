// Writes lang/<code>.txt from the tables below, in the order of lang/_keys.txt. node tools/build_langs.js
const fs = require('fs'), path = require('path');
const root = path.join(__dirname, '..');
const keys = fs.readFileSync(path.join(root, 'lang/_keys.txt'), 'utf8').split('\n').filter(Boolean);
const L = require('./langs.json');
for (const [code, t] of Object.entries(L)) {
  if (t.length !== keys.length + 1) { console.error(code, 'has', t.length - 1, 'of', keys.length); process.exitCode = 1; continue; }
  const lines = ['language: ' + t[0], '# JokerMenu - ' + code + '. Each line: English = translation'];
  keys.forEach((k, i) => lines.push(k + ' = ' + t[i + 1]));
  fs.writeFileSync(path.join(root, 'lang', code + '.txt'), lines.join('\n') + '\n');
  console.log(code, 'ok');
}
