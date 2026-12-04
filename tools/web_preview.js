// Serves network/main/page.html with a simulated API (same answers as network/main/web.cpp),
// drives it in a browser (upload, rename, delete, zip entries, updates, errors) and saves
// out/preview/web-<lang>.png, web-zip-<lang>.png and web-versions-<lang>.png.
// It checks the page, not the board: the API of the board is tested on the hardware.
// Usage: node tools/web_preview.js [en|es|pt|it|fr]
const fs = require('fs');
const http = require('http');
const os = require('os');
const path = require('path');
const zlib = require('zlib');
const { chromium } = require('playwright');
const ROOT = path.join(__dirname, '..');
const page = fs.readFileSync(path.join(ROOT, 'network/main/page.html'));
const lang = process.argv[2] || 'en';
const EMU = ['espectrum', 'cpcesp', 'mspx'];
const files = new Map([
  ['espectrum/ESPectrum.1.4.11.bin', [1572864, 1735000000]],
  ['espectrum/Betas/ESPectrum.1.5.rc6.bin', [1616000, 1764000000]],
  ['cpcesp/CPCESP-1.0.zip', [812000, 1763000000]],
  ['cpcesp/all.zip', [5400000, 1764800000]],
  ['mspx/MSPX.0.27.683.1.alpha.bin', [1426000, 1762000000]],
]);
const valid = p => { const a = p.split('/'); return EMU.includes(a[0]) && a.length >= 2 && a.length <= 5 && a.slice(1).every(x => x && !x.startsWith('.')); };
// contents of the zip entries the page can download: compressed here, decompressed by the page
const entryData = name => Buffer.from(name.repeat(4000));
const zips = new Map([
  ['cpcesp/CPCESP-1.0.zip', [['CPCESP-1.0.bin', 1822384, true]]],
  ['cpcesp/all.zip', [['Prereleases/CPCESP.0.90.pr4.bin', 934896, true], ['Prereleases/CPCESP.0.90.pr5.bin', 988192, true],
                      ['readme.txt', 1200, true]]],
]);
// the version of version.txt runs on the board; the next minor one is "new" on GitHub
const CUR = fs.readFileSync(path.join(ROOT, 'version.txt'), 'utf8').trim().replace(/-.*/, '');
const NEXT = CUR.replace(/^(\d+)\.(\d+)\..*/, (m, a, b) => `${a}.${Number(b) + 1}.0`);
// versions on GitHub, as /api/github/scan answers
const offers = [
  { target: 'loader', repo: 'bmo00/loader-retroespmachine', tag: `v${NEXT}`, version: `${NEXT}`, asset: `loader-update-${NEXT}.bin`, size: 369248, date: '2026-12-20', prerelease: false, sha256: true, state: 'new' },
  { target: 'network', repo: 'bmo00/loader-retroespmachine', tag: `v${NEXT}`, version: `${NEXT}`, asset: `network-${NEXT}.bin`, size: 988160, date: '2026-12-20', prerelease: false, sha256: true, state: 'new' },
  { target: 'espectrum', repo: 'EremusOne/ESPectrum', tag: 'v1.4.15', version: '1.4.15', asset: 'ESPectrum.1.4.15.bin', size: 1655840, date: '2026-03-01', prerelease: false, sha256: true, state: 'new' },
  { target: 'espectrum', repo: 'EremusOne/ESPectrum', tag: 'v1.4.11', version: '1.4.11', asset: 'ESPectrum.1.4.11.bin', size: 1649312, date: '2025-08-11', prerelease: false, sha256: true, state: 'on_card' },
  { target: 'cpcesp', repo: 'EremusOne/CPCESP_alpha', tag: '0.85', version: '0.85', asset: 'CPCESP.0.85.bin', size: 926128, date: '2025-06-13', prerelease: false, sha256: true, state: 'on_card' },
  { target: 'cpcesp', repo: 'EremusOne/CPCESP_alpha', tag: '0.84.1', version: '0.84.1', asset: 'CPCESP.0.84.1.bin', size: 930096, date: '2024-07-07', prerelease: false, sha256: false, state: 'new' },
].map((o, id) => ({ id, ...o }));
let scanned = false, scanning = 0;
let version = `${CUR}`, loader = `${CUR}`, down = 0;  // down: the board is restarting until then
const json = (res, code, body) => { res.writeHead(code, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(body)); };

const server = http.createServer((req, res) => {
  const u = new URL(req.url, 'http://x'), q = k => u.searchParams.get(k) || '';
  if (Date.now() < down) return req.socket.destroy();
  if (u.pathname === '/') { res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8' }); return res.end(page); }
  if (u.pathname === '/api/info')
    return json(res, 200, { version, loader, lang, free: 7.1e9, total: 7.9e9,
      emulators: [{ key: 'espectrum', title: 'ESPectrum' }, { key: 'cpcesp', title: 'CPCESP' }, { key: 'mspx', title: 'MSPX' }] });
  if (u.pathname === '/api/list')
    return json(res, 200, [...files].filter(([p]) => p.startsWith(q('emu') + '/')).sort()
      .map(([p, [size, time]]) => zips.has(p)
        ? { path: p, size, time, entries: zips.get(p).map(([name, size, ok]) => ({ name, size, ok })) }
        : { path: p, size, time }));
  const entry = q('entry');
  if (entry && u.pathname === '/api/download') {
    const data = entryData(entry), packed = zlib.deflateRawSync(data);
    res.writeHead(200, { 'X-Zip-Method': '8', 'X-Zip-Size': String(data.length),
                         'X-Zip-Crc': zlib.crc32(data).toString(16).padStart(8, '0') });
    return res.end(packed);
  }
  if (entry && (u.pathname === '/api/delete' || u.pathname === '/api/rename')) {
    const list = zips.get(q('path')), i = list ? list.findIndex(e => e[0] === entry) : -1;
    if (i < 0) return json(res, 404, { error: 'missing' });
    if (u.pathname === '/api/delete') list.splice(i, 1);
    else if (list.some(e => e[0] === q('to'))) return json(res, 422, { error: 'zipedit' });
    else list[i][0] = q('to');
    if (!list.length) { zips.delete(q('path')); files.delete(q('path')); }
    return json(res, 200, {});
  }
  if (u.pathname === '/api/upload') {
    const p = q('path');
    let n = 0, head = null;
    req.on('data', d => { if (head === null) head = d[0]; n += d.length; });
    req.on('end', () => {
      if (!valid(p) || !/\.(bin|zip)$/i.test(p)) return json(res, 400, { error: 'path' });
      if (files.has(p) && q('replace') !== '1') return json(res, 409, { error: 'exists' });
      if (p.endsWith('.bin') && head !== 0xE9) return json(res, 422, { error: 'content' });
      files.set(p, [n, Number(q('mtime'))]);
      json(res, 200, {});
    });
    return;
  }
  if (u.pathname === '/api/system') {
    const parts = [];
    req.on('data', d => parts.push(d));
    req.on('end', () => {
      const b = Buffer.concat(parts), text = (from, n) => b.subarray(from, from + n).toString().replace(/\0.*$/s, '');
      const project = text(80, 32), v = text(48, 32);
      if (project === 'esp32-loader') { loader = v; return json(res, 200, { kind: 'loader', version: v }); }
      if (project !== 'loader-network') return json(res, 422, { error: 'project' });
      json(res, 200, { kind: 'network', version: v });
      down = Date.now() + 3000;
      setTimeout(() => { version = v; }, 3000);
    });
    return;
  }
  if (u.pathname === '/api/github/scan') {
    // start=1 starts a search that takes two more questions (peek=1), with its steps
    if (q('start') === '1') { scanning = 2; scanned = true; }
    const running = q('peek') === '1' && scanning > 0 ? scanning-- > 0 : q('start') === '1';
    const steps = [{ what: 'clock', repo: 'pool.ntp.org', state: 'done', bytes: 0, offers: 0, fresh: 0 },
      { what: 'loader', repo: 'bmo00/loader-retroespmachine', state: 'done', bytes: 21000, offers: 2, fresh: 2 },
      { what: 'espectrum', repo: 'EremusOne/ESPectrum', state: running ? 'working' : 'done', bytes: 46000, offers: 2, fresh: 1 },
      { what: 'cpcesp', repo: 'EremusOne/CPCESP_alpha', state: running ? 'waiting' : 'done', bytes: 0, offers: 2, fresh: 1 }];
    return json(res, 200, { running, fresh: offers.filter(o => o.state === 'new').length,
                            offers: scanned ? offers : [], errors: [], steps });
  }
  if (u.pathname === '/api/github/get') {
    const o = offers[Number(q('id'))];
    if (!o) return json(res, 404, { error: 'missing' });
    if (o.target === 'loader') { loader = o.version; o.state = 'installed'; return json(res, 200, { done: 'loader' }); }
    o.state = 'on_card';
    files.set(o.target + '/' + o.asset, [o.size, 1767000000]);
    return json(res, 200, { done: 'saved' });
  }
  if (u.pathname === '/api/delete') return files.delete(q('path')) ? json(res, 200, {}) : json(res, 404, { error: 'missing' });
  if (u.pathname === '/api/rename') {
    const from = q('path'), to = q('to');
    if (!valid(to)) return json(res, 400, { error: 'path' });
    if (files.has(to)) return json(res, 409, { error: 'exists' });
    files.set(to, files.get(from)); files.delete(from);
    return json(res, 200, {});
  }
  json(res, 404, { error: 'missing' });
});

(async () => {
  await new Promise(r => server.listen(0, r));
  const url = `http://127.0.0.1:${server.address().port}/`;
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'web-preview-'));
  const good = path.join(tmp, 'ESPectrum.1.5.bin'), bad = path.join(tmp, 'notes.bin');
  fs.writeFileSync(good, Buffer.concat([Buffer.from([0xE9, 4, 2, 0x20]), Buffer.alloc(200000)]));
  fs.writeFileSync(bad, 'hello');
  // app images: header, app description with version and project name
  const appImage = (project, v) => { const b = Buffer.alloc(4096); b[0] = 0xE9; b.writeUInt32LE(0xABCD5432, 32);
                                     b.write(v, 48); b.write(project, 80); return b; };
  const newLoader = path.join(tmp, `loader-update-${NEXT}.bin`), newNetwork = path.join(tmp, `network-${NEXT}.bin`);
  fs.writeFileSync(newLoader, appImage('esp32-loader', `${NEXT}`));
  fs.writeFileSync(newNetwork, appImage('loader-network', `${NEXT}`));
  const browser = await chromium.launch();
  const p = await browser.newPage({ viewport: { width: 1000, height: 780 }, deviceScaleFactor: 2 });
  const errors = [], dialogs = [];
  p.on('pageerror', e => { errors.push(e.message); if (process.env.DEBUG) console.log('pageerror', e.message); });
  p.on('dialog', d => { dialogs.push(d.message()); d.type() === 'prompt' ? d.accept('Stable/ESPectrum.1.4.11.bin') : d.accept(); });
  const check = (ok, what) => { console.log((ok ? 'ok   ' : 'FAIL ') + what); if (!ok) process.exitCode = 1; };
  const rows = () => p.$$eval('#files tr td:first-child', t => t.map(x => x.textContent));
  const shows = name => p.waitForFunction(n => [...document.querySelectorAll('#files td')].some(t => t.textContent === n), name);
  const gone = name => p.waitForFunction(n => ![...document.querySelectorAll('#files td')].some(t => t.textContent === n), name);

  await p.goto(url);
  await p.waitForSelector('#files tr td');
  check((await rows()).includes('Betas/ESPectrum.1.5.rc6.bin'), 'list with folders');
  await p.setInputFiles('#pick', [good, bad]);
  await p.waitForFunction(() => document.querySelectorAll('#queue span').length === 2);
  check((await rows()).includes('ESPectrum.1.5.bin'), 'upload');
  check((await p.textContent('#queue span.bad')) !== '', 'rejected file reported');
  await p.setInputFiles('#pick', [good]);
  await p.waitForSelector('#queue div:last-child span');
  check(dialogs.some(d => d.includes('ESPectrum.1.5.bin')), 'replace asked');
  await (await (await p.$('#files tr:has-text("ESPectrum.1.4.11.bin")')).$$('button'))[1].click();
  await shows('Stable/ESPectrum.1.4.11.bin');
  check(true, 'rename into a folder');
  await (await p.$('#files tr:has-text("ESPectrum.1.5.bin") button.del')).click();
  await gone('ESPectrum.1.5.bin');
  check(true, 'delete');
  await p.click('nav button:nth-child(2)');
  await p.waitForSelector('button.tree:has-text("CPCESP-1.0.zip")');
  check(true, 'tabs');
  // entries of a zip
  await p.click('nav button:nth-child(2)');
  await p.click('button.tree:has-text("all.zip")');
  await shows('Prereleases/CPCESP.0.90.pr4.bin');
  check(true, 'zip opened as a subtree');
  const [dl] = await Promise.all([p.waitForEvent('download'),
    (await p.$('tr.entry:has-text("CPCESP.0.90.pr5.bin") button')).click()]);
  const got = fs.readFileSync(await dl.path());
  check(dl.suggestedFilename() === 'CPCESP.0.90.pr5.bin' && got.equals(entryData('Prereleases/CPCESP.0.90.pr5.bin')),
        'entry downloaded, decompressed and checked by the page');
  p.removeAllListeners('dialog');
  p.on('dialog', d => { dialogs.push(d.message()); d.type() === 'prompt' ? d.accept('Old/CPCESP.0.90.pr4.bin') : d.accept(); });
  await (await (await p.$('tr.entry:has-text("CPCESP.0.90.pr4.bin")')).$$('button'))[1].click();
  await shows('Old/CPCESP.0.90.pr4.bin');
  check(true, 'entry renamed');
  await (await p.$('tr.entry:has-text("readme.txt") button.del')).click();
  await gone('readme.txt');
  check(true, 'entry deleted');
  await p.evaluate(() => { document.getElementById('queue').textContent = ''; });
  await p.screenshot({ path: path.join(ROOT, `out/preview/web-zip-${lang}.png`) });
  p.removeAllListeners('dialog');
  p.on('dialog', d => { dialogs.push(d.message()); d.type() === 'prompt' ? d.accept('Stable/ESPectrum.1.4.11.bin') : d.accept(); });
  await p.click('nav button:nth-child(1)');

  // picture for the README: a transfer in progress
  await p.click('nav button:nth-child(1)');
  await shows('Betas/ESPectrum.1.5.rc6.bin');
  await p.evaluate(() => {
    document.getElementById('queue').textContent = '';
    const row = document.createElement('div');
    row.textContent = 'ESPectrum.1.5.rc7.bin ';
    const bar = document.createElement('progress'); bar.max = 1; bar.value = 0.4;
    row.append(bar); document.getElementById('queue').append(row);
  });
  fs.mkdirSync(path.join(ROOT, 'out/preview'), { recursive: true });
  await p.screenshot({ path: path.join(ROOT, `out/preview/web-${lang}.png`) });
  await p.evaluate(() => { document.getElementById('queue').textContent = ''; });

  // versions on GitHub: search, table by emulator, get one, get all the new ones
  await p.click('#vscan');
  await p.waitForSelector('#vlist table');
  check((await p.$$eval('#vlist h4', h => h.map(x => x.textContent))).join('|') === 'Loader|' + (lang === 'es' ? 'App de red' : 'Network app') + '|ESPectrum|CPCESP',
        'versions grouped by what they are for');
  await p.screenshot({ path: path.join(ROOT, `out/preview/web-versions-${lang}.png`), fullPage: true });
  await (await p.$('#vlist tr:has-text("CPCESP.0.84.1.bin") button')).click();
  await p.waitForFunction(() => /CPCESP\.0\.84\.1\.bin/.test(document.getElementById('vstate').textContent));
  check(offers[5].state === 'on_card' && files.has('cpcesp/CPCESP.0.84.1.bin'), 'emulator version saved to its folder');
  await p.click('#vall');
  await p.waitForFunction(() => document.getElementById('vall').hidden);
  check(offers[2].state === 'on_card', 'all the new emulator versions got');
  await (await p.$(`#vlist tr:has-text("loader-update-${NEXT}.bin") button`)).click();
  await p.waitForFunction(v => document.getElementById('vstate').textContent.includes(v), NEXT);
  check(loader === `${NEXT}`, 'loader installed from GitHub');
  loader = `${CUR}`;

  // updates of the loader and of the network app
  dialogs.length = 0;
  await p.setInputFiles('#syspick', newLoader);
  await p.waitForFunction(v => document.getElementById('versions').textContent.includes(v), NEXT);
  check(dialogs.some(d => d.includes(`${CUR}`) && d.includes(`${NEXT}`)), 'loader update asked with versions');
  await p.setInputFiles('#syspick', bad);
  await p.waitForSelector('#sysstate.bad');
  check(true, 'other files refused before sending');
  await p.setInputFiles('#syspick', newNetwork);
  await p.waitForFunction(v => document.getElementById('versions').textContent.split(v).length > 2, NEXT, { timeout: 30000 });
  await p.waitForFunction(() => !document.getElementById('sysstate').textContent.includes('...'), null, { timeout: 30000 });
  check(true, 'network app update, page waits for the restart');
  await p.evaluate(() => { document.getElementById('sysstate').textContent = ''; });
  check(errors.length === 0, 'no script errors ' + errors.join(' '));
  await browser.close();
  server.close();
  for (const f of [good, bad, newLoader, newNetwork]) fs.unlinkSync(f);
  fs.rmdirSync(tmp);
})().catch(e => { console.error(e.stack); process.exit(1); });
