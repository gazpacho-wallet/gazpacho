// SPDX-License-Identifier: MIT
// Settings > Chain sources (spec/local-api.md 20.3.1, D-chainwire-3 to -9): the sources in use and what each
// says, an Electrum server's key confirmed after it is shown (kind A), a change that waits for its sources and is
// sent with the password and every host repeated, the one-operator limit accepted in words, a password refused,
// a source unreachable (waiting, then the other accepted alone), "swap now", and the sources disagreeing.
// TEST ONLY: against gz-api-fake (ports/api/fake/fake_chain.c).
import { test, expect, startFake, allow, signIn, FAKE, PASS } from './helpers.mjs';

test.skip(!FAKE, 'GZ_API_FAKE is not set');

let fake;
test.afterEach(() => fake && fake.stop());

const KEY = '5a1e0f3c9b8d7e6f5a4b3c2d1e0f9a8b7c6d5e4f3a2b1c0d9e8f7a6b5c4d3e2f';
const LIMIT = 'One source: it can hide a transaction from you, or delay one, and the app cannot compare';

// The password dialog of a kind A change: filled, sent with `button`, one attempt a second (4.3).
async function password(page, button, pass = PASS) {
  const dlg = page.locator('dialog');
  await page.waitForTimeout(1100);
  await dlg.getByLabel('Password', { exact: true }).fill(pass);
  await dlg.getByRole('button', { name: button }).click();
}

test('chain sources: shown, a key confirmed, a change pending with every host repeated, then swapped now', async ({ page }, info) => {
  fake = await startFake({ locked: true });
  allow(info, fake);
  await signIn(page, fake);
  await page.goto(fake.url + '#/settings');
  await page.locator('#chain-sources-link').click();
  await expect(page).toHaveURL(/#\/settings\/chain$/);

  // In use: the own node answering, the Electrum server waiting for its key; the cookie named by its path only.
  const table = page.locator('#sources-table');
  await expect(table.locator('tr[data-source="localhost:38332"] .src-state')).toHaveText('Answering');
  await expect(table.locator('tr[data-source="electrum.example:50002"] .src-state')).toContainText('Key not confirmed');
  await expect(page.locator('#sources-disagree')).toHaveCount(0);
  await expect(page.locator('#one-source')).toHaveCount(0);
  await expect(page.locator('#chain-waiting')).toHaveCount(0);

  // The key: shown in full before it is confirmed; Cancel sends nothing; a wrong password is refused in the
  // dialog; the right one sends the key twice with the password.
  let keys = 0;
  page.on('request', (r) => { if (r.url().endsWith('/api/v1/settings/connections/chain/key')) keys++; });
  await page.locator('[data-key-for="electrum.example:50002"]').click();
  await expect(page.locator('#key-to-confirm')).toHaveText(KEY);
  await page.locator('dialog').getByRole('button', { name: 'Cancel' }).click();
  expect(keys).toBe(0);
  await page.locator('[data-key-for="electrum.example:50002"]').click();
  await password(page, 'Confirm the key', 'not the passphrase at all');
  await expect(page.locator('dialog [data-code="wrong_passphrase"]')).toBeVisible();
  const confirmed = page.waitForRequest((r) => r.url().endsWith('/api/v1/settings/connections/chain/key'));
  await password(page, 'Confirm the key');
  expect((await confirmed).postDataJSON()).toEqual({ address: 'electrum.example:50002', key: KEY, confirm_key: KEY, passphrase: PASS });
  await expect(table.locator('tr[data-source="electrum.example:50002"] .src-state')).toHaveText('Answering');
  await expect(page.locator('[data-key-for]')).toHaveCount(0);

  // A password in the settings is refused, with the reason, and nothing is saved.
  const rows = page.locator('#source-rows .src-row');
  await expect(rows).toHaveCount(2);
  await rows.nth(0).locator('.src-settings').fill('localhost:38332,user=gz,password=hunter2');
  await page.locator('#accept-one').check();
  await page.locator('#save-sources').click();
  await password(page, 'Change the sources');
  await expect(page.locator('#sources-msg')).toContainText('password');
  await expect(page.locator('#pending')).toHaveCount(0);

  // Sources set here are one operator, you: refused until the limit is accepted, in the plan's words.
  await rows.nth(0).locator('.src-settings').fill('localhost:38332,cookie=/n/signet/.cookie');
  await rows.nth(1).getByRole('button', { name: 'Remove' }).click();
  await page.locator('#accept-one').uncheck();
  await expect(page.locator('#one-source-accept')).toBeVisible();
  await expect(page.locator('#one-source-accept')).toContainText(LIMIT);
  await expect(page.locator('#one-source-accept')).toContainText('one operator, you');
  await page.locator('#save-sources').click();
  await password(page, 'Change the sources');
  await expect(page.locator('#sources-msg')).not.toBeEmpty();
  await expect(page.locator('#pending')).toHaveCount(0);

  // Accepted: every host shown in the dialog and repeated in the request, with the password.
  await page.locator('#accept-one').check();
  await page.locator('#save-sources').click();
  await expect(page.locator('#hosts-to-confirm li')).toHaveText(['localhost:38332']);
  const saved = page.waitForRequest((r) => r.method() === 'PATCH' && r.url().endsWith('/api/v1/settings/connections'));
  await password(page, 'Change the sources');
  const body = (await saved).postDataJSON();
  expect(body.chain).toEqual({ sources: [{ kind: 'own-node', settings: 'localhost:38332,cookie=/n/signet/.cookie' }], accept_one_source: true });
  expect(body.confirm_hosts).toEqual(['localhost:38332']);
  expect(body.passphrase).toBe(PASS);
  expect(typeof body.based_on_version).toBe('number');

  // Pending: the sources in use go on while the new one catches up; the person may swap now.
  await expect(page.locator('#pending-state')).toContainText('Checking the new sources');
  await expect(page.locator('#pending-table tr[data-source="localhost:38332"]')).toHaveCount(1);
  await expect(page.locator('#sources-table tr[data-source="electrum.example:50002"]')).toHaveCount(1);
  await page.locator('#swap-now').click();
  const swapped = page.waitForRequest((r) => r.url().endsWith('/api/v1/settings/connections/chain/swap-now'));
  await password(page, 'Swap now');
  const sb = (await swapped).postDataJSON();
  expect(sb.confirm).toBe('swap_now');
  expect(typeof sb.confirm_version).toBe('number');
  await expect(page.locator('#pending')).toHaveCount(0);
  await expect(page.locator('#sources-table tr[data-source="electrum.example:50002"]')).toHaveCount(0);
  await expect(page.locator('#one-source')).toContainText('One source.');
});

test('chain sources: one unreachable: waiting, then the other accepted alone with the password', async ({ page }, info) => {
  fake = await startFake({ locked: true });
  allow(info, fake);
  await signIn(page, fake);
  await page.goto(fake.url + '#/settings/chain');
  const rows = page.locator('#source-rows .src-row');
  await rows.nth(1).locator('.src-settings').fill('gone.example:50002');
  await page.locator('#accept-one').check();
  await page.locator('#save-sources').click();
  await password(page, 'Change the sources');
  const w = page.locator('#chain-waiting');
  await expect(w).toContainText('One chain source is unreachable: waiting.');
  await expect(w).toContainText('gone.example:50002');
  await page.locator('#accept-one-now').click();
  await expect(page.locator('dialog')).toContainText(LIMIT);
  const accepted = page.waitForRequest((r) => r.url().endsWith('/api/v1/settings/connections/chain/accept-one-source'));
  await password(page, 'Accept');
  expect((await accepted).postDataJSON()).toEqual({ confirm: 'accept_one_source', confirm_unreachable: 'gone.example:50002', passphrase: PASS });
  await expect(w).toContainText('using the other alone, as you accepted');
  await expect(page.locator('#accept-one-now')).toHaveCount(0);
});

test('chain sources: two that disagree are shown as disagreeing', async ({ page }, info) => {
  fake = await startFake({ locked: true });
  allow(info, fake);
  await signIn(page, fake);
  await page.goto(fake.url + '#/settings/chain');
  const rows = page.locator('#source-rows .src-row');
  await rows.nth(1).locator('select').selectOption('esplora');
  await rows.nth(1).locator('.src-settings').fill('https://lies.example/api');
  await page.locator('#accept-one').check();
  await page.locator('#save-sources').click();
  await expect(page.locator('#hosts-to-confirm li')).toHaveText(['localhost:38332', 'https://lies.example/api']);
  await password(page, 'Change the sources');
  await expect(page.locator('#sources-disagree')).toContainText('The sources disagree.');
  await expect(page.locator('#sources-table tr[data-source="https://lies.example/api"] .src-state')).toHaveText('Disagrees');
});
