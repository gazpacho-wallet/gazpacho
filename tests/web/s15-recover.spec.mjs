// SPDX-License-Identifier: MIT
// Slice 1.5: the host takes back a factory's coins (spec/local-api.md 15.6,
// INTERIM; UX plan SC-3 to SC-6): planned, preview, confirm with the password
// and the echo, progress to done, and every error the preview or the confirm
// can give. Against the fake backend's Slice 1.5 scene. TEST ONLY.
import { test, expect, startFake, allow, signIn, FAKE, PASS } from './helpers.mjs';

test.skip(!FAKE, 'GZ_API_FAKE is not set');
test.use({ timezoneId: 'UTC' });

let fake;
test.afterEach(() => fake && fake.stop());
async function start(page, info, lines = []) {
  fake = await startFake({ locked: true });
  allow(info, fake);
  await page.clock.setFixedTime(new Date('2026-11-11T22:00:00Z'));
  await fake.cmd('s15');
  for (const l of lines) await fake.cmd(l);
  await signIn(page, fake);
}

// Every POST to the recover call, as the page sent it.
function confirms(page) {
  const sent = [];
  page.on('request', (r) => {
    if (r.method() === 'POST' && /\/host\/factories\/fac_h015\/recover$/.test(new URL(r.url()).pathname)) sent.push(r.postDataJSON());
  });
  return sent;
}

async function password(page, pass = PASS) {
  await page.waitForTimeout(1100); // one password attempt a second (4.3)
  await page.locator('dialog').getByLabel('Password', { exact: true }).fill(pass);
  await page.locator('dialog').getByRole('button', { name: 'Recover' }).click();
}

test('planned, then Recover now: the preview, the password with the echo, progress through every step, done', async ({ page }, info) => {
  await start(page, info);
  const sent = confirms(page);
  await page.goto(fake.url + '#/factory/fac_h015');
  // SC-3: the date first, the height after, and the condition
  await expect(page.locator('#recovery')).toHaveAttribute('data-state', 'planned');
  await expect(page.locator('#recovery')).toContainText('Coins come back by themselves from Sun 20 Dec, about 20:30 (block 334,175), while the program is unlocked. About 82,528 sats.');
  await page.locator('#recover-now').click();
  // SC-4: each transaction, the totals, the address in full, the warning
  const tx = page.locator('#recover-transactions li');
  await expect(tx).toHaveCount(2);
  await expect(tx.nth(0)).toContainText('Opens the tree · valid now · fee 17 sats, paid in the tree · leaves 240 sats in an anchor');
  await expect(tx.nth(1)).toContainText('Takes back 82,554 sats · from Sun 20 Dec, about 20:30 (block 334,175) · fee 26 sats');
  const totals = page.locator('#recover-totals');
  await expect(totals).toContainText('Back to this wallet82,528 sats');
  await expect(totals).toContainText('Fees43 sats');
  await expect(totals).toContainText('Left on chain240 sats');
  await expect(totals).toContainText('tb1pfakerecover' + '0'.repeat(48) + '7');
  await expect(totals).toContainText('a new address of this wallet (index 7)');
  await expect(page.locator('#recover')).toContainText('This ends the factory for every member. It cannot be undone.');
  // the confirm: a wrong password does nothing
  await page.getByRole('button', { name: 'Recover', exact: true }).click();
  await password(page, 'not the password');
  await expect(page.locator('dialog [data-code="wrong_passphrase"]')).toBeVisible();
  await password(page);
  await expect(page.locator('#recovery')).toHaveAttribute('data-state', 'running');
  // exactly the preview's id and amount were echoed, with the password, once
  const acted = sent.filter((b) => b.passphrase === PASS);
  expect(acted).toHaveLength(1);
  expect(acted[0]).toMatchObject({ preview_id: 'pv_r15_1', confirm: 'recover', confirm_back_sat: 82528 });
  // SC-5: started by you; back so far; the steps
  await expect(page.locator('#recovery')).toContainText('You started this.');
  await expect(page.locator('#recover-back')).toContainText('Back so far: 0 sats of about 82,528 sats.');
  await expect(page.locator('#recover-steps li').nth(0)).toHaveAttribute('data-state', 'sent');
  for (let i = 0; i < 2; i++) await fake.cmd('recover-step');
  await expect(page.locator('#recover-steps li').nth(1)).toHaveAttribute('data-state', 'waiting');
  await expect(page.locator('#recover-next')).toContainText('Nothing to do. The next step is due Sun 20 Dec, about 20:30 (block 334,175); keep the program unlocked then.');
  for (let i = 0; i < 4; i++) await fake.cmd('recover-step');
  await expect(page.locator('#recovery')).toHaveAttribute('data-state', 'done');
  await expect(page.locator('#recovery')).toContainText('Done. 82,528 sats back in this wallet. Fees 43 sats.');
  await expect(page.locator('#factory')).toContainText('Ended');
  // Activity: who decided each, and the sweep's saved copy (txid, in, out, fee, rate, index)
  await page.goto(fake.url + '#/activity');
  await expect(page.locator('#activity li[data-kind="host_recovery_started"]')).toContainText('decided by you');
  await expect(page.locator('#activity li[data-kind="host_recovery_started"]')).toContainText('You started it.');
  const swept = page.locator('#activity li[data-kind="host_recovery_swept"][data-who="the_app"]');
  await expect(swept).toContainText('decided by the app, by itself, under the factory\'s timeout');
  await expect(swept).toContainText('82,528 sats back in this wallet.');
  await swept.getByRole('link', { name: 'The saved copy' }).click();
  const spend = page.locator('#saved-spend');
  await expect(spend).toContainText('Transaction: 6e2f1b0d4c8a3f5e7d9b1c2a4f6e8d0b3c5a7f9e1d2b4c6a8f0e2d3c5b7a9f1e');
  await expect(spend).toContainText('In: 82,554 sats');
  await expect(spend).toContainText('Out: 82,528 sats');
  await expect(spend).toContainText('Fee: 26 sats');
  await expect(spend).toContainText('Fee rate: 0.1 sat/vB');
  await expect(spend).toContainText('To: this wallet, address index 7');
});

test('preview_expired: the new plan is shown and said so, and the old one is never sent again', async ({ page }, info) => {
  await start(page, info, ['recover-next preview_expired']);
  const sent = confirms(page);
  await page.goto(fake.url + '#/factory/fac_h015/recover');
  await expect(page.locator('#recover')).toHaveAttribute('data-preview', 'pv_r15_1');
  await page.getByRole('button', { name: 'Recover', exact: true }).click();
  await password(page);
  await expect(page.locator('#recover')).toContainText('The plan changed (a new block or a new address). Here is the new one.');
  await expect(page.locator('#recover')).toHaveAttribute('data-preview', 'pv_r15_2');
  await expect(page.locator('#recover-totals')).toContainText('(index 8)');
  await page.waitForTimeout(500);
  expect(sent).toHaveLength(1);                            // nothing resent by itself
  expect(sent[0].preview_id).toBe('pv_r15_1');
  // the person confirms the new plan: it is sent with the new id
  await page.getByRole('button', { name: 'Recover', exact: true }).click();
  await password(page);
  await expect(page.locator('#recovery')).toHaveAttribute('data-state', 'running');
  expect(sent.map((b) => b.preview_id)).toEqual(['pv_r15_1', 'pv_r15_2']);
  expect(new Set(sent.map((b) => b.request_id)).size).toBe(2);
});

const ERRORS = [
  ['not_yet', 'Nothing to take back yet. The next output is due from Sun 20 Dec, about 20:30 (block 334,175).'],
  ['nothing_to_recover', 'Nothing is left to take back. This factory is done.'],
  ['member_owed', 'Every output left has a member below it who is owed. Nothing can be taken back by you. (1 member owed.)'],
  ['payout_tree', 'This factory pays its members at the end. There is nothing for you to take back by a timeout.'],
  ['chain_in_doubt', 'Gazpacho cannot check the chain now. Try again when the chain servers agree.'],
  ['no_recovery_plan', 'This factory went live before automatic recovery existed. Recover it by hand.'],
  ['not_live', 'This factory is not live (it is waiting for its funding, or it has ended). Nothing to take back.'],
];
for (const [code, words] of ERRORS) {
  test(`the preview answers ${code}: plain words, and nothing to confirm`, async ({ page }, info) => {
    await start(page, info, ['recover-next ' + code]);
    await page.goto(fake.url + '#/factory/fac_h015/recover');
    await expect(page.locator(`#recover [data-code="${code}"]`)).toHaveText(words);
    await expect(page.getByRole('button', { name: 'Recover', exact: true })).toHaveCount(0);
  });
}

test('started by itself at the timeout; no plan says nothing about coins coming back', async ({ page }, info) => {
  await start(page, info, ['recover-auto']);
  await page.goto(fake.url + '#/factory/fac_h015');
  await expect(page.locator('#recovery')).toContainText('It started by itself at the factory\'s timeout.');
  await page.goto(fake.url + '#/activity');
  await expect(page.locator('#activity li[data-kind="host_recovery_started"]')).toContainText('decided by the app, by itself');
  await fake.cmd('recover-none');
  await page.goto(fake.url + '#/factory/fac_h015');
  await expect(page.locator('#recovery')).toHaveAttribute('data-state', 'none');
  await expect(page.locator('#recovery')).toContainText('Gazpacho has no automatic recovery plan for this factory.');
  await expect(page.locator('#recovery')).not.toContainText(/come back/i);
});
