// SPDX-License-Identifier: MIT
// Settings > Diagnostics (spec/diagnostics.md 11.1): the switch with its
// source, the writer's state, the record (empty in the fake), and Erase with
// the words of B-L4. TEST ONLY: against gz-api-fake, which keeps the mode only.
import { test, expect, startFake, allow, signIn, FAKE } from './helpers.mjs';

test.skip(!FAKE, 'GZ_API_FAKE is not set');

let fake;
test.afterEach(() => fake && fake.stop());

test('diagnostics: turned on and off from Settings, the record read, erased after the warning', async ({ page }, info) => {
  fake = await startFake({ locked: true });
  allow(info, fake);
  await signIn(page, fake);
  await page.goto(fake.url + '#/settings');
  await page.locator('#diag-link').getByRole('link', { name: 'Open diagnostics' }).click();
  await expect(page).toHaveURL(/#\/settings\/diagnostics$/);

  const state = page.locator('#diag-state');
  await expect(state).toContainText('NowOff');
  await expect(state).toContainText('WriterOff');
  await expect(page.locator('#diag-entries')).toHaveText('Nothing recorded yet.');

  // On for an hour: the program says on, by the person, writing.
  const patched = page.waitForRequest((r) => r.method() === 'PATCH' && r.url().endsWith('/api/v1/settings/diagnostics'));
  await state.getByRole('button', { name: 'On for 1 hour' }).click();
  expect((await patched).postDataJSON()).toEqual({ mode: '1h' });
  await expect(page.locator('#diag-state')).toContainText('turned on by you');
  await expect(page.locator('#diag-state')).toContainText('WriterWriting');
  await expect(page.locator('#diag-state').getByRole('button', { name: 'On for 1 hour' })).toHaveCount(0);

  // A filter goes into the query, plain.
  await page.locator('#diag-type').fill('net.recv');
  await page.locator('#diag-component').selectOption('net');
  const read = page.waitForRequest((r) => r.url().includes('/api/v1/diagnostics/entries'));
  await page.locator('#diag-record').getByRole('button', { name: 'Show', exact: true }).click();
  const q = new URL((await read).url()).searchParams;
  expect([q.get('type'), q.get('component'), q.get('level')]).toEqual(['net.recv', 'net', null]);

  // Off.
  await page.locator('#diag-state').getByRole('button', { name: 'Turn off' }).click();
  await expect(page.locator('#diag-state')).toContainText('NowOff');

  // Erase: the warning first, Cancel sends nothing; Erase sends the echo.
  let erases = 0;
  page.on('request', (r) => { if (r.url().endsWith('/api/v1/diagnostics/erase')) erases++; });
  await page.locator('#diag-erase').click();
  const dlg = page.locator('dialog');
  await expect(dlg).toContainText("Copies of this device's files made elsewhere, such as a disk backup, can still be read with your password or your 24 words.");
  await dlg.getByRole('button', { name: 'Cancel' }).click();
  expect(erases).toBe(0);
  await page.locator('#diag-erase').click();
  const erased = page.waitForRequest((r) => r.url().endsWith('/api/v1/diagnostics/erase'));
  await page.locator('dialog').getByRole('button', { name: 'Erase' }).click();
  expect((await erased).postDataJSON()).toEqual({ confirm: 'erase_diagnostics' });
  await expect(page.locator('#toasts')).toContainText('Erased 0 files.');
  expect(erases).toBe(1);
});

// 11.1 and 20.5: the record's filters into the query; Follow a chain, drawn by
// cause; an export made from the filters and saved once. The fake keeps no
// record, so the three reads are answered here, in the browser, with entries
// of the program's own form (TEST ONLY).
test('diagnostics: the filters, a chain followed, an export made and saved once', async ({ page }, info) => {
  fake = await startFake({ locked: true });
  allow(info, fake);
  const RUN = '0123456789abcdef0123456789abcdef';
  const rec = (seq, type, c, extra) => Object.assign({ v: 1, run: RUN, seq, t_ms: seq * 1000, mono_ms: seq, c, type, corr: 40,
    factory: 7, lobby: null, channel: null }, extra);
  const chainEntries = [rec(40, 'chain.report', 'chain', { report: 'new_tip' }),
    rec(41, 'engine.step_begin', 'engine', { cause: 40, event: 'chain' }),
    rec(42, 'engine.action', 'engine', { cause: 41 }),
    rec(43, 'runner.carry', 'runner', { cause: 42 }),
    rec(44, 'engine.step_end', 'engine', { cause: 41 })];
  const reads = [];
  await page.route('**/api/v1/diagnostics/entries?**', (r) => {
    reads.push(new URL(r.request().url()).searchParams);
    r.fulfill({ json: { level: 'redacted', entries: [rec(44, 'engine.step_end', 'engine', { cause: 41 }),
      rec(9, 'program.start', 'program', { corr: 9 })], next_cursor: null, entries_invalid: 0, segments_unreadable: 0 } });
  });
  const chains = [];
  await page.route('**/api/v1/diagnostics/chains/**', (r) => {
    chains.push(r.request().url());
    r.fulfill({ json: { run: RUN, corr: 40, level: 'redacted', entries: chainEntries } });
  });
  const posts = [];
  await page.route('**/api/v1/diagnostics/exports', (r) => {
    posts.push(r.request().postDataJSON());
    r.fulfill({ status: 202, json: { export_id: 'exp_1', state: 'ready' } });
  });
  let files = 0;
  await page.route('**/api/v1/diagnostics/exports/exp_1', (r) =>
    r.fulfill({ json: { export_id: 'exp_1', state: 'ready', level: 'redacted', entries: 2, bytes: 4096 } }));
  await page.route('**/api/v1/diagnostics/exports/exp_1/file', (r) => {
    files++;
    if (files > 1) return r.fulfill({ status: 404, json: { code: 'not_found', message: 'x', field: null, params: {} } });
    r.fulfill({ status: 200, headers: { 'content-type': 'application/gzip' }, body: Buffer.from([0x1f, 0x8b, 8, 0]) });
  });

  await signIn(page, fake);
  await page.goto(fake.url + '#/settings/diagnostics');
  await expect(page.locator('#diag-entries li')).toHaveCount(2);

  // The filters: the ids as typed, the times as seconds of the page's own clock.
  await page.locator('#diag-factory').fill('fac_7');
  await page.locator('#diag-lobby').fill('3');
  await page.locator('#diag-from').fill('2026-12-01T10:00');
  await page.locator('#diag-to').fill('2026-12-01T11:30');
  await page.locator('#diag-component').selectOption('engine');
  const [fromS, toS] = await page.evaluate(() => [new Date('2026-12-01T10:00').getTime() / 1000, new Date('2026-12-01T11:30').getTime() / 1000]);
  await page.locator('#diag-record').getByRole('button', { name: 'Show', exact: true }).click();
  await expect.poll(() => reads.length).toBe(2);
  const q = reads[1];
  expect([q.get('factory'), q.get('lobby'), q.get('from'), q.get('to'), q.get('component')]).toEqual(['fac_7', '3', String(fromS), String(toS), 'engine']);

  // Follow a chain: one request for the entry's corr in its run; drawn in seq order, each under its cause.
  await page.locator('#diag-entries li[data-seq="44"]').getByRole('button', { name: 'Follow this chain' }).click();
  await expect(page.locator('#diag-chain-entries li')).toHaveCount(5);
  expect(chains.length).toBe(1);
  const cu = new URL(chains[0]);
  expect([cu.pathname, cu.searchParams.get('run'), cu.searchParams.get('level')]).toEqual(['/api/v1/diagnostics/chains/40', RUN, null]);
  const drawn = await page.locator('#diag-chain-entries li').evaluateAll((ls) => ls.map((l) => [l.dataset.seq, l.dataset.depth]));
  expect(drawn).toEqual([['40', '0'], ['41', '1'], ['42', '2'], ['43', '3'], ['44', '2']]);
  await expect(page.locator('#diag-chain')).toContainText('5 entries');

  // Export: the body from the filters, exactly; then saved once, under its name.
  await expect(page.locator('#diag-export')).toContainText('anyone who gets this file can read it');
  await page.locator('#diag-export-make').click();
  await expect(page.locator('#diag-export-ready')).toContainText('Entries2');
  expect(posts).toEqual([{ level: 'redacted', from: fromS, to: toS, filters: { component: 'engine', factory: 'fac_7', lobby: '3' } }]);
  const dl = page.waitForEvent('download');
  await page.locator('#diag-export-save').click();
  const d = await dl;
  expect(d.suggestedFilename()).toBe('gazpacho-diagnostics-redacted.jsonl.gz');
  await expect(page.locator('#diag-export-save')).toBeDisabled();
  await expect(page.locator('#diag-export-saved')).toContainText('one download only');
  expect(files).toBe(1);
});
