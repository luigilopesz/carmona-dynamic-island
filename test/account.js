// Reads what account.cpp wrote and says who owns what: node test/account.js <folder with account-*.txt> <island.map>
// One table over the four states on stdout, and the full account of each file beside it (.summary.txt).
const fs = require('fs'), path = require('path');
const [dir, mapFile] = process.argv.slice(2);
if (!mapFile) { console.log('node test/account.js <folder> <island.map>'); process.exit(2); }

// ---------- the island's symbols ----------
const symbols = [];
let preferred = 0;
for (const line of fs.readFileSync(mapFile, 'utf8').split(/\r?\n/)) {
    let m = line.match(/Preferred load address is ([0-9a-f]+)/);
    if (m) preferred = parseInt(m[1], 16);
    m = line.match(/^ [0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16})\s/);
    if (m && parseInt(m[2], 16) > preferred) symbols.push([parseInt(m[2], 16) - preferred, m[1]]);
}
symbols.sort((a, b) => a[0] - b[0]);
function plain(name) {   // enough of the decoration taken off to read it
    if (!name.startsWith('?')) return name;
    if (name.startsWith('??2@') || name.startsWith('??_U@')) return 'operator new';
    const m = name.match(/^\?(\?\$|\?_?[0-9A-Z]|\$)?(.*?)@@/);
    if (!m) return name.slice(0, 80);
    const parts = m[2].split('@').filter(p => p && !/^[0-9]$/.test(p));
    const special = m[1] === '??0' ? 'ctor ' : m[1] === '??1' ? 'dtor ' : m[1] === '??R' ? 'lambda ' : '';
    return (special + parts.slice(0, 3).reverse().join('::')).replace(/\?\$/g, '').slice(0, 80);
}
function symbol(rva) {
    let lo = 0, hi = symbols.length - 1;
    while (lo < hi) { const mid = (lo + hi + 1) >> 1; if (symbols[mid][0] <= rva) lo = mid; else hi = mid - 1; }
    return symbols.length ? plain(symbols[lo][1]) : '?';
}
const resolve = f => f.startsWith('island+') ? 'island!' + symbol(parseInt(f.slice(7), 16)) : f.replace(/\+[0-9a-f]+(?=\(|$)/, '').replace('.dll', '');

const GENERIC = /^(ntdll|kernel32|KERNELBASE|ucrtbase|msvcp_win|msvcrt)\b/i;
const CRT = /^island!(std::|operator new|_?malloc|_?calloc|_?realloc|_recalloc|_malloc_base|_calloc_base|_realloc_base|__std_|_Allocate)/;
function owner(stack) {   // the module that asked, and the island's own function under it if there is one
    if (!stack) return 'before the hooks (loader, C runtime start)';
    const frames = stack.map(resolve).filter(f => !f.includes('account::'));   // the hooks themselves
    const first = frames.find(f => !GENERIC.test(f) && !CRT.test(f)) || frames[0];
    const module = first.split(/[!(]/)[0];
    const ours = frames.find(f => f.startsWith('island!') && !CRT.test(f));
    const inner = module === 'island' ? '' : module;
    return (inner ? inner + ' <- ' : '') + (ours ? ours.replace('island!', '') : '(no frame of ours)');
}

const KB = 1024, fix = v => (v / KB).toFixed(0).padStart(7);
function read(file) {
    const a = { C: [], H: [], B: [], R: [], S: new Map(), T: [] };
    for (const line of fs.readFileSync(file, 'utf8').split(/\r?\n/)) {
        const w = line.split(' ');
        if (w[0] === 'P') a.priv = +w[1], a.ws = +w[2], a.hooks = w.slice(3).join(' ').trim();
        else if (w[0] === 'C') a.C.push({ commit: +w[1], ws: +w[2], name: w.slice(3).join(' ') });
        else if (w[0] === 'L') a.listed = +w[1];
        else if (w[0] === 'H') a.H.push({ i: +w[1], commit: +w[2], busy: +w[3], count: +w[4], mode: +w[5], process: +w[6] });
        else if (w[0] === 'B') a.B.push({ heap: +w[1], size: +w[2], stack: +w[3] });
        else if (w[0] === 'R') a.R.push({ base: w[1], type: w[2], commit: +w[3], ws: +w[4], protect: w[5], kind: +w[6], heap: +w[7], stack: +w[8], sign: w[9], file: w.slice(10).join(' ') });
        else if (w[0] === 'S') a.S.set(+w[1], w.slice(2));
        else if (w[0] === 'T') a.T.push({ stack: +w[2], start: w.slice(3).join(' ') });
    }
    return a;
}
function group(items, key, size) {
    const by = new Map();
    for (const item of items) {
        const k = key(item), g = by.get(k) || { key: k, bytes: 0, count: 0, first: item };
        g.bytes += size(item), ++g.count, by.set(k, g);
    }
    return [...by.values()].sort((x, y) => y.bytes - x.bytes);
}
const rows = (list, n) => list.slice(0, n).map(g => `${fix(g.bytes)} KB ${String(g.count).padStart(6)} x  ${g.key}`)
    .concat(list.length > n ? [`${fix(list.slice(n).reduce((s, g) => s + g.bytes, 0))} KB          (${list.length - n} more)`] : []).join('\n');

const files = fs.readdirSync(dir).filter(f => /^account-\d+-\d+\.txt$/.test(f))
    .map(f => ({ f, run: +f.split('-')[1], state: +f.split('-')[2].split('.')[0] }));
const names = ['rest', 'song', 'used', 'rest again'];
const table = new Map();
for (const { f, run, state } of files) {
    const a = read(path.join(dir, f));
    const who = id => owner(a.S.get(id));
    const out = [];
    out.push(`run ${run}, ${names[state]}: private ${fix(a.priv)} KB, listed ${fix(a.listed)} KB, without an owner ${fix(a.priv - a.listed)} KB (${((a.priv - a.listed) / a.priv * 100).toFixed(1)} %); hooks: ${a.hooks}`);
    out.push('\n--- by kind (commit, private working set)');
    for (const c of a.C) out.push(`${fix(c.commit)} KB ${fix(c.ws)} KB  ${c.name}`);
    out.push('\n--- the heaps (committed, in use, blocks; mode 2 = low fragmentation)');
    for (const h of a.H) out.push(`heap ${h.i}${h.process ? ' (process)' : ''}: ${fix(h.commit)} KB ${fix(h.busy)} KB ${h.count} mode ${h.mode}`);
    const busy = a.H.reduce((s, h) => s + h.busy, 0), committed = a.H.reduce((s, h) => s + h.commit, 0);
    out.push(`all heaps: committed ${fix(committed)} KB, in use ${fix(busy)} KB, free or kept by the heap ${fix(committed - busy)} KB`);
    out.push('\n--- heap blocks in use, by owner');
    out.push(rows(group(a.B, b => who(b.stack), b => b.size), 45));
    const big = a.B.filter(b => b.size >= 16 * KB);
    out.push('\n--- heap blocks of 16 KB and more, by size and owner');
    out.push(rows(group(big, b => `${b.size} B  ${who(b.stack)}`, b => b.size), 40));
    out.push('\n--- the stacks of the largest of them');
    for (const g of group(big.filter(b => b.size >= 200 * KB), b => `${b.size} ${b.stack}`, b => b.size))
        out.push(`${g.count} x ${g.first.size} B:\n    ` + (a.S.get(g.first.stack) || ['(before the hooks)']).map(resolve).join('\n    '));
    out.push('\n--- private memory outside the heaps and stacks, by who asked');
    out.push(rows(group(a.R.filter(r => r.kind === 3 || r.kind === 4 || r.kind === 5), r => `${r.kind === 5 ? '[exec] ' : ''}${r.stack ? who(r.stack) : r.sign === 'ffeeffee' ? 'a segment of an NT heap no walk lists' : r.sign === 'ddeeddee' ? 'a segment heap' : '(made before the hooks, or without the calls hooked)'}`, r => r.commit), 30));
    out.push('\n--- the largest of those, with stacks');
    for (const g of group(a.R.filter(r => r.kind >= 3 && r.kind <= 5 && r.stack), r => r.stack, r => r.commit).slice(0, 8))
        out.push(`${fix(g.bytes)} KB in ${g.count} regions:\n    ` + a.S.get(g.key).map(resolve).join('\n    '));
    out.push('\n--- written pages of images, by file');
    out.push(rows(group(a.R.filter(r => r.type === 'I'), r => r.file, r => r.commit), 20));
    out.push('\n--- written pages of mapped views, by file');
    out.push(rows(group(a.R.filter(r => r.type === 'M'), r => r.file, r => r.commit), 10));
    out.push('\n--- threads, by where they start (committed stack)');
    out.push(rows(group(a.T, t => resolve(t.start), t => t.stack), 30));
    fs.writeFileSync(path.join(dir, f.replace('.txt', '.summary.txt')), out.join('\n') + '\n');
    const put = (k, v) => { const t = table.get(k) || [[], [], [], []]; t[state].push(v); table.set(k, t); };
    put('private bytes', a.priv);
    for (const c of a.C) put(c.name, c.commit);
    put('without an owner', a.priv - a.listed);
    put('(heaps: in use)', busy);
    put('(heaps: free or kept)', committed - busy);
}
const median = v => { v = [...v].sort((x, y) => x - y); return v.length ? (v[(v.length - 1) >> 1] + v[v.length >> 1]) / 2 : 0; };
console.log(`\nthe account, KB (median of ${new Set(files.map(f => f.run)).size} runs); each file's full account is beside it in ${dir}`);
console.log(''.padEnd(52) + names.map(n => n.padStart(12)).join(''));
for (const [k, v] of table) console.log(k.padEnd(52) + v.map(s => (median(s) / KB).toFixed(0).padStart(12)).join(''));
