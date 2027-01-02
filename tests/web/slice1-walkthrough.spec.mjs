// SPDX-License-Identifier: MIT
// The Slice 1 walkthrough (docs/SLICES.md, "Done when"), through the interface:
// a host and three members, each a separate gazpacho-test process with its own
// data folder and local API, form a factory on a real chain, every action
// clicked in the web screens. A fourth member, whose conditions stop fitting,
// is seen refusing on its own screen and on the host's.
//
//   1. Every party makes its wallet in the interface: the six-word password,
//      the 24 words shown and checked, a preset.
//   2. The host's Hosting screen shows an address to receive coins; the run's
//      chain helper pays it; "Check again" shows the coin, with no restart.
//   3. The host writes terms (target 3, minimum 3, small channels, a short
//      life and wind-down) and opens the lobby with its password.
//   4. The refusing member adds the host, joins ready, then tightens its
//      conditions (fewest members 4): its own check refuses; both screens show it.
//   5. Three members add the host and join ready: the lobby starts at its
//      target, the round is signed, the host funds it by itself, the funding is
//      buried, and every screen shows the factory Active; the Factories screen
//      lists it, and its screen shows the lobby, the tree and the confirmations,
//      which count up by themselves when a block comes.
//   6. A second factory straight after; both on every seated party's screens.
//   7. Every party stopped and started again, signed in: both factories listed
//      with the same ids, live, with the tree and the confirmations.
//
// Opt in: run by tools/slice1-run.py, which starts the chain (regtest node or
// signet servers), pays the host and records the run. It needs GZ_PROGRAM and
// GZ_S1_CTL (the run's control address); skipped otherwise. Screenshots and a
// written log go to GZ_S1_OUT. Never in CI, never on a workstation holding a
// wallet. The 24 words are read from the page only to type three of them back
// at the check; they are never written to a file, a screenshot or a log.
import { test, expect } from '@playwright/test';
import { spawn } from 'node:child_process';
import { appendFileSync, mkdirSync, mkdtempSync, readFileSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:net';
import { join } from 'node:path';
import { IDLE_DEFAULT_MS, fillSecret, idleLines, signInCap, withoutSecrets } from './slice1-idle.mjs';

const EXE = process.env.GZ_PROGRAM;
const CTL = process.env.GZ_S1_CTL;
const OUT = process.env.GZ_S1_OUT || '';
const WORK = process.env.GZ_S1_WORK || '';
const CHAIN = JSON.parse(process.env.GZ_S1_CHAIN_ARGS || '[]');
const EXTRA = JSON.parse(process.env.GZ_S1_EXTRA_ARGS || '[]');
const FUND_SAT = Number(process.env.GZ_S1_FUND_SAT || '200000');
const CHANNEL_SAT = Number(process.env.GZ_S1_CHANNEL_SAT || '10000');
const LIFETIME = Number(process.env.GZ_S1_LIFETIME || '144');
const WINDDOWN = Number(process.env.GZ_S1_WINDDOWN || '432');
const LIVE_MS = Number(process.env.GZ_S1_LIVE_MS || '600000');
const FUND_MS = Number(process.env.GZ_S1_FUND_MS || '600000');
// Regtest rehearsal only: the parties' idle sign-out, shortened by the test build (0: the program's
// own 15 minutes). The walkthrough then waits that long and more, with no input, before the long
// waits, and checks that every seated party was signed out and signed in again.
const IDLE_MS = Number(process.env.GZ_S1_IDLE_MS || '0');

test.skip(!EXE || !CTL || !OUT || !WORK, 'run by tools/slice1-run.py (GZ_PROGRAM, GZ_S1_CTL, GZ_S1_OUT, GZ_S1_WORK)');
test.setTimeout(Number(process.env.GZ_S1_TIMEOUT_MS || '1800000'));
test.use({ actionTimeout: 30000, navigationTimeout: 30000 });

let shotNo = 0;
// Known gaps (docs/notes/integration.md 11): each checked where it falls; while it stands the walkthrough
// goes on and its summary lists it. One found working fails the walkthrough, so it is updated.
const knownGaps = new Set();
function knownGap(id, what) {
  knownGaps.add(id);
  log('EXPECTED RED ' + id + ': ' + what);
}
// Every screenshot masks the 24 words and the check's fields, and none is taken while the words
// are on screen: a failure inside makeWallet leaves that page blank first (reviews of #139, A M6).
const secretParts = (page) => [page.locator('ol.words, #sixwords, input[data-word], input[type=password]')];
const showingWords = new Set();
// Every password of the run, held in memory only: removed from any error text before it is written
// (summary.json, walkthrough.log) or rethrown to the reporter.
const passwords = new Set();
function log(line) {
  const s = new Date().toISOString() + ' ' + line;
  console.log(s);
  if (OUT) appendFileSync(join(OUT, 'walkthrough.log'), s + '\n');
}
async function shot(page, what) {
  shotNo += 1;
  const name = String(shotNo).padStart(2, '0') + '-' + what.replace(/[^a-z0-9]+/gi, '-').toLowerCase() + '.png';
  await page.screenshot({ path: join(OUT, name), fullPage: true, mask: secretParts(page) });
  log('screenshot ' + name + ': ' + what);
}

function freePort() {
  return new Promise((resolve) => {
    const s = createServer();
    s.listen(0, '127.0.0.1', () => { const p = s.address().port; s.close(() => resolve(p)); });
  });
}

// One gazpacho-test process on its own folder; start() may be called again on the same folder.
async function party(name, role, extra) {
  const dir = mkdtempSync(join(WORK, name + '-'));
  const data = join(dir, 'd');
  mkdirSync(data, { mode: 0o700 });
  const port = await freePort();
  const p = { name, role, dir, data, port, url: `http://127.0.0.1:${port}/`, origin: `http://127.0.0.1:${port}`, out: '', all: '', runs: 0, proc: null };
  p.start = async () => {
    p.runs += 1;
    p.out = '';   // this run's output, for until(); p.all keeps every run's, for the checks at the end
    const args = ['--data-dir', data, '--role', role, '--name', name, '--interface-port', String(port),
      '--test-engines', '0', ...CHAIN, ...EXTRA, ...extra];
    const logFile = join(OUT, `${name}-${p.runs}.log`);
    writeFileSync(logFile, 'args: ' + args.join(' ') + '\n');
    p.proc = spawn(EXE, args, { env: { ...process.env, XDG_RUNTIME_DIR: dir }, stdio: ['ignore', 'pipe', 'pipe'] });
    const take = (b) => { p.out += b; p.all += b; appendFileSync(logFile, b); };
    p.proc.stdout.on('data', take);
    p.proc.stderr.on('data', take);
    p.exited = new Promise((r) => p.proc.on('exit', r));
    const m = await p.until(new RegExp('interface listening http://127\\.0\\.0\\.1:' + port + '/|interface refused port=\\d+ why=([^\\n]*)'), 60000);
    if (m[1] !== undefined) {
      // No SO_REUSEADDR on the interface port (local-api.md 3.1): after a stop, the port can stay
      // taken for up to a minute by connections the old process closed. Started again after it.
      log(`${name}: the interface port was refused (${m[1]}); starting again in 65 s`);
      await p.stop();
      await new Promise((r) => setTimeout(r, 65000));
      p.runs -= 1;
      return p.start();
    }
    log(`${name}: started (run ${p.runs})`);
  };
  p.until = async (re, ms = 30000) => {
    const end = Date.now() + ms;
    for (;;) {
      const m = p.out.match(re);
      if (m) return m;
      if (Date.now() > end) throw new Error(name + ': no ' + re + ' in its output (see ' + name + '-' + p.runs + '.log)');
      await new Promise((r) => setTimeout(r, 200));
    }
  };
  p.stop = async () => {
    if (!p.proc || p.proc.exitCode !== null) return;
    p.proc.kill('SIGTERM');
    await Promise.race([p.exited, new Promise((r) => setTimeout(r, 30000))]);
    if (p.proc.exitCode === null) p.proc.kill('SIGKILL');
  };
  await p.start();
  return p;
}

// Every page is watched as tests/web/helpers.mjs watches its page: requests only to that
// party's own API, no secret-looking address, no script error, no CSP report.
async function newPage(browser, p, watched) {
  const page = await (await browser.newContext({ viewport: { width: 1280, height: 900 } })).newPage();
  const w = { page, origin: p.origin, requests: [], problems: [] };
  page.on('request', (r) => w.requests.push(r.url()));
  page.on('pageerror', (e) => w.problems.push(p.name + ' page error: ' + e.message));
  page.on('console', (m) => { if (/Content Security Policy|Trusted ?Type/i.test(m.text())) w.problems.push(p.name + ' console: ' + m.text()); });
  watched.push(w);
  return page;
}

// First run in the interface: the program's redirect file, "Make a new wallet", the six words
// typed back as the password, the 24 words shown, three of them checked, the Everyday preset.
async function makeWallet(page, p) {
  await page.goto('file://' + join(p.data, 'first-run.html'));
  await expect(page.getByRole('heading', { name: 'Welcome to Gazpacho' })).toBeVisible();
  await page.getByRole('button', { name: 'Make a new wallet' }).click();
  const six = (await page.locator('#sixwords').innerText()).trim();
  passwords.add(six);
  await fillSecret(page.getByLabel(/Type the six words once/), six, p.name + ': the six words');
  await page.getByRole('button', { name: 'Make the wallet' }).click();
  showingWords.add(page);
  await page.getByRole('button', { name: 'Show the words' }).click();
  await expect(page.locator('ol.words li')).toHaveCount(24);
  const words = await page.locator('ol.words li').allInnerTexts();   // held here only, for the check
  await page.getByRole('button', { name: 'I wrote them down: check them' }).click();
  const fields = page.locator('input[data-word]');
  await expect(fields).toHaveCount(3);
  // The one-a-second rule counts from the wallet's making: on a busy machine the check can land inside
  // that second; the screen then says "Too many tries. Wait a second and try again." and empties the fields. A
  // person waits, types them again and presses Check; so does the walkthrough, at most three times (G6,
  // docs/notes/integration.md 11). The words stay in memory only until the check passes.
  const done = page.getByText('Your words are written down correctly.');
  const tooMany = page.getByText(/^Too many tries\. Wait /);
  for (let attempt = 1; ; attempt++) {
    for (let i = 0; i < 3; i++) {
      const pos = Number(await fields.nth(i).getAttribute('data-word'));
      await fillSecret(fields.nth(i), words[pos - 1].replace(/^\s*\d+[.)]?\s*/, '').trim(), p.name + ': a word of the check');
    }
    await fillSecret(page.getByLabel('Password', { exact: true }), six, p.name + ': the password at the check');
    await page.waitForTimeout(1100);   // one password check a second (the encrypted storage)
    await page.getByRole('button', { name: 'Check', exact: true }).click();
    await expect(done.or(tooMany).first()).toBeVisible();
    if (await done.isVisible()) break;
    if (attempt >= 3) { words.length = 0; throw new Error(p.name + ': the backup check was refused as too many attempts three times'); }
    log(p.name + ': the backup check said "Too many tries"; typing the words again');
    await expect(page.getByRole('button', { name: 'Check', exact: true })).toBeEnabled({ timeout: 15000 });
  }
  words.length = 0;
  await expect(done).toBeVisible();
  showingWords.delete(page);
  await expect(page.getByRole('button', { name: 'Use this preset' })).toBeVisible();
  const everyday = page.getByLabel('Everyday');
  if (await everyday.count()) await everyday.check();   // the program's preset list; Everyday is the screen's default
  await shot(page, p.name + ' conditions preset');
  await page.getByRole('button', { name: 'Use this preset' }).click();
  await page.getByRole('button', { name: 'Go to Home' }).click();
  await expect(page.locator('body')).toHaveAttribute('data-chrome', 'app');
  await expect(page.locator('#doing')).not.toBeEmpty();
  await shot(page, p.name + ' wallet made, home');
  log(`${p.name}: wallet made in the interface; 24 words checked`);
  return six;
}

async function signIn(page, p, pass) {
  await page.goto(p.url);
  await fillSecret(page.getByLabel('Password', { exact: true }), pass, p.name + ': sign in');
  await page.getByRole('button', { name: /^(Unlock|Sign in)$/ }).click();
  await expect(page.locator('body')).toHaveAttribute('data-chrome', 'app');
}

async function ctl(path, body) {
  const headers = { 'X-Slice1-Token': process.env.GZ_S1_CTL_TOKEN || '' };
  if (body) headers['Content-Type'] = 'application/json';
  const r = await fetch(CTL + path, body ? { method: 'POST', body: JSON.stringify(body), headers } : { headers });
  if (!r.ok) throw new Error('control ' + path + ': ' + r.status + ' ' + (await r.text()));
  return r.json();
}

async function askHost(page, p, hostAddr) {
  await page.goto(p.url + '#/lobbies');
  await page.getByLabel('Add a host by its address').fill(hostAddr);
  await page.getByRole('button', { name: 'Ask this host' }).click();
  await expect(page.locator('#query-note')).toContainText('The host answered.', { timeout: 60000 });
}

async function findAndJoin(page, p, hostAddr, pass, lobbyName = 'Slice 1 walkthrough') {
  await askHost(page, p, hostAddr);
  const link = page.locator('#lobbies-fit li a', { hasText: lobbyName });
  await expect(link.first()).toBeVisible();
  await shot(page, p.name + ' lobbies that fit');
  await link.first().click();
  await page.waitForTimeout(1100);
  await shot(page, p.name + ' review and join');
  await page.locator('#join').click();
  const dlg = page.locator('dialog');
  if (await dlg.getByLabel('Password', { exact: true }).isVisible().catch(() => false)) {
    await fillSecret(dlg.getByLabel('Password', { exact: true }), pass, p.name + ': the password to join');
    await dlg.getByRole('button', { name: 'Join', exact: true }).click();
  }
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'ready', { timeout: 60000 });
  await shot(page, p.name + ' joined ready');
  log(`${p.name}: joined the lobby, ready`);
  return page.url();
}

// The long waits (the host's coin, the funding, its burial) outlast the idle sign-out (local-api.md
// 4.7: 15 minutes without input; background refreshes never count). As a person coming back would,
// the walkthrough then signs in again with that party's password, and says so in its log and a
// screenshot. The password is typed into the masked field only, never logged or shown.
// Only the idle rule's sign-out is healed: the party's program must have logged a new
// "api session N signed out (idle)" line (ports/api/session.c) for each sign-in again. A session
// revoked, replaced or ended early for any other reason fails the walkthrough.
const owner = new Map();   // page -> { p, pass, run, idleSeen }
function own(page, p, pass) {
  owner.set(page, { p, pass, run: p.runs, idleSeen: idleLines(p.out) });
}
async function signedOut(page) {
  return page.getByRole('heading', { name: 'Sign in', exact: true }).isVisible().catch(() => false);
}
// A new idle line in the party's output since its last sign-in again; waits a moment, as the
// program writes it from its idle tick while the session ends.
async function idleLineSeen(w) {
  if (w.run !== w.p.runs) { w.run = w.p.runs; w.idleSeen = 0; }   // a new process: a new output
  for (const end = Date.now() + 15000; ;) {
    if (idleLines(w.p.out) > w.idleSeen) { w.idleSeen += 1; return true; }
    if (Date.now() > end) return false;
    await new Promise((r) => setTimeout(r, 200));
  }
}
async function signInAgain(page) {
  const w = owner.get(page);
  if (!w || !(await signedOut(page))) return false;
  if (!(await idleLineSeen(w))) {
    throw new Error(w.p.name + ': signed out while waiting, but its program logged no new "api session N signed out (idle)" ' +
      'line: not the idle rule (see ' + w.p.name + '-' + w.p.runs + '.log)');
  }
  const back = page.url();
  for (let attempt = 1; ; attempt++) {
    await page.waitForTimeout(1100);   // one password check a second (the encrypted storage)
    await fillSecret(page.getByLabel('Password', { exact: true }), w.pass, w.p.name + ': sign in again');
    await page.getByRole('button', { name: 'Sign in', exact: true }).click();
    const ok = await expect(page.locator('body')).toHaveAttribute('data-chrome', 'app', { timeout: 60000 })
      .then(() => true, () => false);
    if (ok) break;
    if (attempt >= 3) throw new Error(w.p.name + ': signed out while waiting, and signing in again failed');
  }
  if (page.url() !== back) await page.goto(back);
  w.p.signIns = (w.p.signIns || 0) + 1;
  await shot(page, w.p.name + ' signed out while waiting; signed in again');
  log(`${w.p.name}: signed out while waiting; signed in again`);
  return true;
}

// Wait for an attribute, reloading now and then: on signet this takes half an hour or more. A page
// signed out by the idle rule is signed in again, at most signInCap() times in one wait, and the
// wait's own deadline still holds after each.
async function waitAttr(page, sel, attr, re, ms) {
  const end = Date.now() + ms;
  const cap = signInCap(ms, IDLE_MS || IDLE_DEFAULT_MS);
  let signIns = 0;
  for (let turn = 1; ; turn++) {
    const v = await page.locator(sel).getAttribute(attr, { timeout: 5000 }).catch(() => null);
    if (v !== null && re.test(v)) return v;
    if (await signInAgain(page)) {
      signIns += 1;
      if (signIns > cap) {
        throw new Error(`${owner.get(page).p.name}: signed in again ${signIns} times while waiting for ${sel} ${attr} ` +
          `(at most ${cap} in ${ms} ms): sessions end faster than the idle rule allows`);
      }
      if (Date.now() <= end) continue;   // read the attribute again at once
    }
    if (Date.now() > end) throw new Error(`${sel} ${attr} is ${v}, not ${re}, after ${ms} ms`);
    await page.waitForTimeout(3000);
    if (turn % 20 === 0) await page.reload().catch(() => {});   // once a minute, in case an event was missed
  }
}

// The Factories screen and the newest factory's own screen (local-api.md 16.1; docs/SLICES.md "the screen
// shows the lobby, the tree and the confirmation"): `count` factories live, never "You are in no factory";
// the newest names its lobby, shows the tree with this party's place and its confirmations, at least those
// needed. The ids are kept: after a restart (`again`) each factory has the same id.
async function factoryScreens(pg, pt, n, count, lobbyName, ids, again = false) {
  await signInAgain(pg);
  await pg.goto(pt.url + '#/factories');
  const live = pg.locator('#factories-now li[data-state="live"]');
  await expect(live).toHaveCount(count, { timeout: 120000 });
  await expect(pg.getByText('You are in no factory')).toHaveCount(0);
  const listed = await live.evaluateAll((els) => els.map((e) => e.getAttribute('data-id')));
  if (again) expect(listed, n + ': the same factories, the same ids, after the restart').toEqual(ids[n]);
  else ids[n] = listed;
  await shot(pg, n + ' factories screen: ' + count + ' live' + (again ? ' after the restart' : ''));
  await live.first().locator('a').click();
  await expect(pg.locator('#factory')).toHaveAttribute('data-state', 'live', { timeout: 30000 });
  await expect(pg.locator('#factory-lobby')).toContainText(lobbyName);
  const tree = pg.locator('#factory-tree');
  if (n === 'host') await expect(tree).toContainText('The whole tree has');
  else await expect(tree).toContainText('Your place at level');
  await expect(tree).toContainText('Level 1: each branch splits in');
  const fu = pg.locator('#factory-funding');
  await expect(fu).not.toHaveAttribute('data-confirmations', '', { timeout: 60000 });
  const conf = Number(await fu.getAttribute('data-confirmations'));
  const need = Number(await fu.getAttribute('data-needed'));
  expect(need, n + ': confirmations needed').toBeGreaterThanOrEqual(1);
  expect(conf, n + ': confirmations at least those needed').toBeGreaterThanOrEqual(need);
  await expect(fu).toContainText(' of ' + need);
  await shot(pg, n + ' factory ' + count + ': its lobby, the tree and ' + conf + ' confirmations' + (again ? ' after the restart' : ''));
  log(`${n}: factory ${listed[0]} live from "${lobbyName}", ${conf} of ${need} confirmations; ` +
    ((await tree.locator('li').allInnerTexts()).join(' / ')));
}

// The confirmations count up on an open factory screen as blocks come, with no click and no reload.
async function liveCount(pgs, names) {
  const before = [];
  for (const pg of pgs) before.push(Number(await pg.locator('#factory-funding').getAttribute('data-confirmations')));
  const marks = [];
  for (const pg of pgs) marks.push(await pg.evaluate(() => { window.__gzMark = Math.random(); return window.__gzMark; }));
  await ctl('/mine', { blocks: 1 });
  for (let i = 0; i < pgs.length; i++) {
    await expect.poll(async () => Number(await pgs[i].locator('#factory-funding').getAttribute('data-confirmations')),
      { timeout: 60000, message: names[i] + ': the confirmations rise on the open screen' }).toBeGreaterThan(before[i]);
    expect(await pgs[i].evaluate(() => window.__gzMark), names[i] + ': the same page, not reloaded').toBe(marks[i]);
    log(`${names[i]}: the open factory screen went from ${before[i]} confirmations up, by itself`);
  }
}

test('Slice 1 through the interface: a host and three members form a factory; a fourth refuses on screen', async ({ browser }) => {
  mkdirSync(OUT, { recursive: true });
  const parties = [];
  const watched = [];
  const summary = { chain: process.env.GZ_S1_CHAIN || '', started: new Date().toISOString() };
  try {
    log('walkthrough begins: chain ' + summary.chain);
    // 1. The host: its wallet, an address, its coin.
    const listen = await freePort();
    const host = await party('host', 'host', ['--listen', '127.0.0.1:' + listen, '--max-per-address', '0']);
    parties.push(host);
    let hp = await newPage(browser, host, watched);
    const hostPass = await makeWallet(hp, host);
    own(hp, host, hostPass);
    // Kept beside the host's folder, readable by its owner only, and never logged: the host's
    // timeout sweep (gazpacho-test --test-sweep --test-passphrase-file) needs it to bring the
    // factory's coins and the funding's change back after the end height.
    writeFileSync(join(host.dir, 'passphrase.recovery'), hostPass, { mode: 0o600 });
    // The fund-the-host screen: an address from the program, never one given before.
    await hp.goto(host.url + '#/host');
    // nothing free: 0, or empty while the wallet has not been read (the page then says so, never 0)
    await expect(hp.locator('#host-coins')).toHaveAttribute('data-free-sat', /^0?$/);
    // node_busy until the receive chain has been read since the start: asked again until it answers
    for (const end = Date.now() + 300000; ;) {
      await hp.locator('#host-address-get').click();
      if (await hp.locator('#host-address pre.addr').isVisible({ timeout: 3000 }).catch(() => false)) break;
      await hp.waitForTimeout(3000);
      if (await hp.locator('#host-address pre.addr').isVisible().catch(() => false)) break;
      if (Date.now() > end) throw new Error('no address on the Hosting screen');
    }
    const addr = (await hp.locator('#host-address pre.addr').innerText()).trim();
    expect(addr).toMatch(/^(tb1|bcrt1)p[a-z0-9]+$/);
    await shot(hp, 'host address to receive test coins');
    log('host: the Hosting screen gave the address ' + addr);
    const req = await ctl('/fund', { address: addr });   // the run pays its own configured amount
    log('host: coins asked for, request ' + req.id);
    let fund;
    for (const end = Date.now() + FUND_MS; ;) {
      fund = await ctl('/fund/' + req.id);
      if (fund.state === 'confirmed') break;
      if (fund.state === 'failed') throw new Error('funding failed: ' + fund.error);
      if (Date.now() > end) throw new Error('the host was not paid in time');
      await new Promise((r) => setTimeout(r, 5000));
    }
    summary.host_coin = fund.txid;
    log(`host: paid ${FUND_SAT} sat, txid ${fund.txid}, confirmed`);
    // No restart: "Check again" until the coin shows on the screen.
    for (const end = Date.now() + FUND_MS; ;) {
      await signInAgain(hp);   // the coin can take longer than the idle sign-out on signet
      await hp.locator('#check-again').click();
      await hp.waitForTimeout(3000);
      const free = Number(await hp.locator('#host-coins').getAttribute('data-free-sat'));
      if (free >= FUND_SAT) break;
      if (Date.now() > end) throw new Error('the coin did not show on the Hosting screen (free ' + free + ')');
      await hp.waitForTimeout(12000);
    }
    await shot(hp, 'host coin shown, no restart');
    log('host: the coin shows on the Hosting screen, with no restart');
    expect(host.runs).toBe(1);
    const key = (await host.until(/host key=([0-9a-f]{66})/, 60000))[1];
    const hostAddr = `${key}@127.0.0.1:${listen}`;

    // 2. The host writes terms and opens the lobby.
    await hp.goto(host.url + '#/host/new');
    await hp.getByLabel('Lobby name').fill('Slice 1 walkthrough A');
    await hp.getByLabel(/^Target/).fill('3');
    await hp.getByLabel(/^Minimum/).fill('3');
    await hp.getByLabel('Channel size for each member').fill(String(CHANNEL_SAT));
    await hp.getByLabel('Factory life').fill(String(LIFETIME));
    await hp.getByLabel('Wind-down after the life').fill(String(WINDDOWN));
    await expect(hp.locator('#preview')).toContainText('These terms can be opened.', { timeout: 30000 });
    await expect(hp.locator('#open-lobby')).toBeEnabled();
    await hp.waitForTimeout(1100);
    await shot(hp, 'host terms preview');
    await hp.locator('#open-lobby').click();
    await fillSecret(hp.locator('dialog').getByLabel('Password', { exact: true }), hostPass, 'host: the password to open');
    await hp.locator('dialog').getByRole('button', { name: 'Sign and open' }).click();
    await expect(hp.locator('#host-lobby')).toHaveAttribute('data-stage', 'open', { timeout: 60000 });
    await shot(hp, 'host lobby open');
    log('host: lobby open, target 3, minimum 3, channel ' + CHANNEL_SAT + ' sat, life ' + LIFETIME + ' blocks, wind-down ' +
      WINDDOWN + ' blocks');

    // 3. The members: their wallets.
    const connect = ['--connect', hostAddr];
    const ms = {};
    const pass = {};
    const pages = {};
    for (const n of ['mj', 'mr', 'm1', 'm2', 'm3']) {
      ms[n] = await party(n, 'member', connect);
      parties.push(ms[n]);
      pages[n] = await newPage(browser, ms[n], watched);
      pass[n] = await makeWallet(pages[n], ms[n]);
      own(pages[n], ms[n], pass[n]);
    }

    // 3b. The member whose conditions are not met: its highest joining fee is below the terms'. It finds
    // the lobby by the host's address; the lobby is listed apart, and its screen says why it cannot join.
    const mj = pages.mj;
    await mj.goto(ms.mj.url + '#/conditions');
    await mj.getByLabel('Joining fee, at most').fill('200');
    await mj.locator('#save-conditions').click();
    await expect(mj.locator('#toasts')).toContainText('Saved');
    await shot(mj, 'mj conditions: joining fee at most 200');
    await askHost(mj, ms.mj, hostAddr);
    await expect(mj.locator('#lobbies-fit li a', { hasText: 'Slice 1 walkthrough A' })).toHaveCount(0);
    const mjLink = mj.locator('#lobbies-rest li a', { hasText: 'Slice 1 walkthrough A' });
    await expect(mjLink.first()).toBeVisible();
    await shot(mj, 'mj lobby listed as not fitting');
    await mjLink.first().click();
    const refuse = mj.locator('.notice.bad', { hasText: 'Join is off: this lobby does not fit your conditions.' });
    await expect(refuse).toBeVisible({ timeout: 30000 });
    const refuseText = (await refuse.innerText()).replace(/\s+/g, ' ').trim();
    expect(refuseText).toMatch(/200/);
    expect(refuseText).toMatch(/1\D?000/);
    await expect(mj.locator('#join')).toBeDisabled();
    await shot(mj, 'mj refusing on its screen: does not fit, with the reason');
    summary.join_refusal = refuseText;
    log('mj: its screen says: ' + refuseText);

    // 4. The refusing member: joins ready, then its conditions stop fitting; its own check refuses.
    const mr = pages.mr;
    const mrLobby = await findAndJoin(mr, ms.mr, hostAddr, pass.mr, 'Slice 1 walkthrough A');
    await expect(hp.locator('#host-counts')).toContainText('1 ready of 3', { timeout: 60000 });
    await mr.goto(ms.mr.url + '#/conditions');
    await mr.getByLabel('Fewest members').fill('4');
    await shot(mr, 'mr conditions tightened: fewest members 4');
    await mr.locator('#save-conditions').click();
    await expect(mr.locator('#toasts')).toContainText('Saved');
    await shot(mr, 'mr saved: the app left the lobby that no longer fits');
    log('mr: its screen says: ' + (await mr.locator('#toasts').innerText()).replace(/\s+/g, ' ').trim());
    await expect(hp.locator('#seats tr[data-seat-state="refused"]')).toHaveCount(1, { timeout: 60000 });
    await expect(hp.locator('#host-counts')).toContainText('0 ready of 3', { timeout: 60000 });
    await shot(hp, 'host sees the refusal');
    await mr.goto(mrLobby);
    // you.outcome left, reason conditions_tightened (local-api.md 14.1): the app left, nothing signed
    await expect(mr.locator('#lobby')).toContainText('Your tighter conditions made the app leave.', { timeout: 60000 });
    await expect(mr.locator('#lobby')).toContainText('Nothing was signed.');
    await shot(mr, 'mr refusing on its own screen');
    log('mr: its lobby screen says: ' + ((await mr.locator('#lobby .notice').allInnerTexts()).join(' / ').replace(/\s+/g, ' ').slice(0, 300)));
    log('mr: its tightened conditions made its app leave before signing anything; seen on its screen, and as a refused seat on the host\'s');

    // 5. Three members join ready: the lobby starts at its target.
    for (const n of ['m1', 'm2', 'm3']) await findAndJoin(pages[n], ms[n], hostAddr, pass[n], 'Slice 1 walkthrough A');
    const st = await waitAttr(hp, '#host-lobby', 'data-stage', /ready_check|signing|funding|active/, 120000);
    log('host: the lobby started (' + st + ')');
    await shot(hp, 'host lobby started');
    if (IDLE_MS) {
      // Regtest rehearsal: no input for longer than the idle sign-out, as on signet's burial wait.
      log(`rehearsal: no input for ${IDLE_MS + 15000} ms, past the idle sign-out of ${IDLE_MS} ms`);
      await hp.waitForTimeout(IDLE_MS + 15000);
    }
    await waitAttr(hp, '#host-lobby', 'data-stage', /funding|active/, 900000);
    await shot(hp, 'host signed, funding');
    const f = await host.until(/broadcast-queued id=\d+ txid=([0-9a-f]{64})/, 600000);
    summary.funding_txid = f[1];
    log('host: funding broadcast, txid ' + f[1]);
    for (const n of ['m1', 'm2', 'm3']) {
      await waitAttr(pages[n], '#lobby', 'data-stage', /funding|active/, 300000);
      await shot(pages[n], n + ' signed, waiting for the funding');
    }
    await waitAttr(hp, '#host-lobby', 'data-stage', /^active$/, LIVE_MS);
    await shot(hp, 'host factory active');
    for (const n of ['m1', 'm2', 'm3']) {
      await waitAttr(pages[n], '#lobby', 'data-stage', /^active$/, LIVE_MS);
      await ms[n].until(/fund-report scope=\S+ kind=1/, LIVE_MS);
      await shot(pages[n], n + ' factory active');
    }
    await host.until(/fund-report scope=\S+ kind=1/, LIVE_MS);
    log('every seated party shows the factory Active, each Live by its own chain view');

    // The confirmed factory on every seated party's screens (G1 closed, docs/notes/integration.md 11): the
    // Factories screen lists it live, never "You are in no factory"; its own screen names the lobby that became
    // the factory, shows the tree with this party's place (the host: the whole tree) and the confirmations.
    const seated = () => [['host', hp, host], ...['m1', 'm2', 'm3'].map((k) => [k, pages[k], ms[k]])];
    const factoryIds = {};
    for (const [n, pg, pt] of seated()) {
      await factoryScreens(pg, pt, n, 1, 'Slice 1 walkthrough A', factoryIds);
    }
    // Live: one block while m1's and the host's factory screens are open; each count rises, nothing clicked.
    await liveCount([pages.m1, hp], ['m1', 'host']);

    // 6. Factory 2, straight after, with the same processes: the host's change shows after "Check again",
    // a second lobby, the same three members; mr stays out (its conditions want four members).
    await hp.goto(host.url + '#/host');
    for (const end = Date.now() + FUND_MS; ;) {
      await hp.locator('#check-again').click();
      await hp.waitForTimeout(3000);
      const free = Number(await hp.locator('#host-coins').getAttribute('data-free-sat'));
      if (free >= 100000) { log('host: the Hosting screen shows ' + free + ' sat free, the change of factory 1'); break; }
      if (Date.now() > end) throw new Error('the change of factory 1 did not show on the Hosting screen (free ' + free + ')');
      await hp.waitForTimeout(5000);
    }
    await shot(hp, 'host change shown after factory 1');
    await hp.goto(host.url + '#/host/new');
    await hp.getByLabel('Lobby name').fill('Slice 1 walkthrough B');
    await hp.getByLabel(/^Target/).fill('3');
    await hp.getByLabel(/^Minimum/).fill('3');
    await hp.getByLabel('Channel size for each member').fill(String(CHANNEL_SAT));
    await hp.getByLabel('Factory life').fill(String(LIFETIME));
    await hp.getByLabel('Wind-down after the life').fill(String(WINDDOWN));
    await expect(hp.locator('#preview')).toContainText('These terms can be opened.', { timeout: 30000 });
    await hp.waitForTimeout(1100);
    await hp.locator('#open-lobby').click();
    await fillSecret(hp.locator('dialog').getByLabel('Password', { exact: true }), hostPass, 'host: the password to open');
    await hp.locator('dialog').getByRole('button', { name: 'Sign and open' }).click();
    await expect(hp.locator('#host-lobby')).toHaveAttribute('data-stage', 'open', { timeout: 60000 });
    await shot(hp, 'host second lobby open');
    for (const n of ['m1', 'm2', 'm3']) await findAndJoin(pages[n], ms[n], hostAddr, pass[n], 'Slice 1 walkthrough B');
    await waitAttr(hp, '#host-lobby', 'data-stage', /ready_check|signing|funding|active/, 120000);
    await shot(hp, 'host second lobby started');
    await waitAttr(hp, '#host-lobby', 'data-stage', /funding|active/, 900000);
    for (const n of ['m1', 'm2', 'm3']) {
      await waitAttr(pages[n], '#lobby', 'data-stage', /funding|active/, 300000);
      await shot(pages[n], n + ' second factory signed');
    }
    await waitAttr(hp, '#host-lobby', 'data-stage', /^active$/, LIVE_MS);
    await shot(hp, 'host second factory active');
    for (const n of ['m1', 'm2', 'm3']) {
      await waitAttr(pages[n], '#lobby', 'data-stage', /^active$/, LIVE_MS);
      await shot(pages[n], n + ' second factory active');
    }
    const f2 = [...host.out.matchAll(/broadcast-queued id=\d+ txid=([0-9a-f]{64})/g)].map((m) => m[1]).filter((t) => t !== summary.funding_txid);
    summary.funding_txid_2 = f2[0] || null;
    expect((host.out.match(/sign-begin scope=\S+ .*members=3/g) || []).length).toBe(2);
    log('factory 2: every seated party shows it Active; funding ' + summary.funding_txid_2);

    // Both factories on the screens of every seated party; the refusing members are in none, and say so.
    for (const [n, pg, pt] of seated()) {
      await factoryScreens(pg, pt, n, 2, 'Slice 1 walkthrough B', factoryIds);
    }
    for (const n of ['mj', 'mr']) {
      await signInAgain(pages[n]);
      await pages[n].goto(ms[n].url + '#/factories');
      await expect(pages[n].locator('h1').first()).toHaveText('Factories');
      await expect(pages[n].locator('#factories-now li')).toHaveCount(0);
      await expect(pages[n].getByText('You are in no factory and host none now.')).toBeVisible();
      await shot(pages[n], n + ' in no factory, and its screen says so');
    }
    summary.factory_ids = factoryIds;

    // 7. Every party stopped and started again on its folder, signed in through its screen: both factories
    // listed again with the same ids, live, with their trees and confirmations.
    for (const p of parties) await p.stop();
    for (const p of parties) await p.start();
    await signIn(hp, host, hostPass);
    own(hp, host, hostPass);
    for (const n of ['mj', 'mr', 'm1', 'm2', 'm3']) {
      await signIn(pages[n], ms[n], pass[n]);
      own(pages[n], ms[n], pass[n]);
    }
    log('every party started again and signed in through its screen');
    for (const [n, pg, pt] of seated()) {
      await factoryScreens(pg, pt, n, 2, 'Slice 1 walkthrough B', factoryIds, true);
    }
    await liveCount([pages.m2, hp], ['m2', 'host']);
    await pages.mr.goto(ms.mr.url + '#/factories');
    await expect(pages.mr.getByText('You are in no factory and host none now.')).toBeVisible();

    // The refusing members: never seated, signed nothing, follow no funding.
    expect(ms.mj.all).not.toMatch(/sign-begin|sign-outcome|fund-report/);
    expect(ms.mr.all).not.toMatch(/sign-begin|sign-outcome|fund-report/);
    await mr.goto(ms.mr.url);
    await expect(mr.locator('body[data-chrome="app"], h1:text-is("Sign in")').first()).toBeVisible({ timeout: 30000 });
    await signInAgain(mr);   // idle through the whole burial
    await expect(mr.locator('#doing')).not.toBeEmpty();
    if (IDLE_MS) {
      for (const p of [host, ms.mj, ms.mr, ms.m1, ms.m2, ms.m3]) {
        expect(p.signIns || 0, p.name + ': signed out while waiting, and signed in again').toBeGreaterThan(0);
      }
    }
    await shot(mr, 'mr not in the factory');
    expect(host.all).toMatch(/sign-begin scope=\S+ .*members=3/);
    expect(host.all).not.toMatch(/sign-begin scope=\S+ .*members=4/);
    for (const p of parties) {
      expect(p.all, p.name + ': no node error, repair or fatal line').not.toMatch(/node-error|repair|fatal/i);
      // a boolean, so a failure never prints the password it found (A L8)
      for (const s of [hostPass, ...Object.values(pass)]) expect(p.all.includes(s), p.name + ': a password in its output').toBe(false);
    }
    for (const w of watched) {
      for (const u of w.requests) {
        if (u.startsWith('file://') && u.endsWith('/first-run.html')) continue;
        const url = new URL(u);
        expect(url.origin, 'a request left the local API: ' + u).toBe(w.origin);
        expect(url.hash, 'a fragment in a request address: ' + u).toBe('');
        expect(u, 'a 64-hex segment in an address').not.toMatch(/[0-9a-f]{64}/);
      }
      expect(w.problems).toEqual([]);
    }
    summary.result = 'pass';
    summary.known_gaps = [...knownGaps];
    log(knownGaps.size ? 'walkthrough passed except the known gaps: ' + [...knownGaps].join(', ') : 'walkthrough passed');
  } catch (err) {
    // No password in what is written or rethrown, whatever the error quotes (a fill's call log).
    const raw = String(err && err.message || err);
    const clean = withoutSecrets(raw, [...passwords]);
    const e = clean === raw ? err : new Error(clean);
    summary.result = 'fail';
    summary.error = clean.slice(0, 2000);
    log('walkthrough FAILED: ' + summary.error.split('\n')[0]);
    for (const w of watched) {
      if (showingWords.has(w.page)) await w.page.goto('about:blank').catch(() => {});   // the words never in a file
      await w.page.screenshot({ path: join(OUT, 'fail-' + w.origin.replace(/\D+/g, '') + '.png'), fullPage: true,
        mask: secretParts(w.page) }).catch(() => {});
    }
    throw e;
  } finally {
    summary.ended = new Date().toISOString();
    if (OUT) writeFileSync(join(OUT, 'summary.json'), JSON.stringify(summary, null, 2) + '\n');
    for (const p of parties) await p.stop();
  }
});
