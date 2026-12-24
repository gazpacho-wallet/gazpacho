// SPDX-License-Identifier: MIT
// Slice 1.5: a stuck funding (spec/local-api.md 15.7, owner decision 17c; UX
// plan SC-9): the host's waiting status by level with its deadline date
// first, "Speed up" by a child (a preview, then kind B), a funding with no
// handle, the spend-back sent and done; the member's view, with no button;
// and the host setting speed_up_output. Against the fake. TEST ONLY.
import { test, expect, startFake, allow, signIn, FAKE } from './helpers.mjs';

test.skip(!FAKE, 'GZ_API_FAKE is not set');
test.use({ timezoneId: 'UTC' });

let fake;
test.afterEach(() => fake && fake.stop());
async function start(page, info, lines = []) {
  fake = await startFake({ locked: true });
  allow(info, fake);
  await page.clock.setFixedTime(new Date('2026-11-11T22:00:00Z'));
  for (const l of lines) await fake.cmd(l);
  await signIn(page, fake);
}

test('host: normal, amber, red, each with the deadline date first; speed up by a child, previewed, then sent', async ({ page }, info) => {
  await start(page, info, ['host-funding']);
  const posts = [];
  page.on('request', (r) => { if (r.method() === 'POST' && /speed-up$/.test(new URL(r.url()).pathname)) posts.push(r.postDataJSON()); });
  await page.goto(fake.url + '#/host/lobby/lob_4c08');
  const w = page.locator('#waiting');
  await expect(w).toHaveAttribute('data-level', 'normal');
  // 15.7.1: the facts in plain words, and why it is stuck
  await expect(page.locator('#funding-facts')).toHaveText('Funding is waiting: 3 blocks, paying 0.1 sat/vB, the network wants about 1 sat/vB. Deadline Thu 12 Nov, about 00:45 (block 330,470). The lobby ends in 33 blocks if it does not confirm.');
  await expect(page.locator('#stuck')).toHaveText('It is stuck: it pays less than the network asks now.');
  await expect(w).not.toContainText('spends its coins back');
  await fake.cmd('funding-wait amber');
  await expect(w).toHaveAttribute('data-level', 'amber');
  await expect(w).toHaveClass(/warn/);
  await fake.cmd('funding-wait red');
  await expect(w).toHaveAttribute('data-level', 'red');
  await expect(w).toHaveClass(/bad/);
  await expect(w).toContainText('Deadline Wed 11 Nov, about 22:25 (block 330,442).');
  await expect(w).toContainText('If it is not confirmed by then, Gazpacho spends its coins back to this wallet by itself, so the lobby ends.');
  // speed up: the rate starts at the lowest the servers relay now (1 sat/vB); a preview first
  await w.getByRole('button', { name: 'Speed up' }).click();
  await expect(page.getByLabel('Rate for both transactions together, sat/vB')).toHaveValue('1');
  await page.getByRole('button', { name: 'Preview' }).click();
  // the cost in sats before anything is sent, and the ceiling named
  await expect(page.locator('#speed-preview')).toHaveText('Costs 381 sats: an extra transaction so both transactions together pay 1 sat/vB. It spends this wallet\'s change of 17,173 sats and returns the rest to it. The funding itself does not change, so what the members signed still holds.');
  await expect(page.locator('#waiting')).toContainText('At most 1 sat/vB (ten times the funding\'s own rate).');
  expect(posts).toHaveLength(0);                         // nothing sent by the preview
  await page.locator('#waiting').getByRole('button', { name: 'Pay 381 sats to speed up' }).click();
  await expect(page.locator('#sped-up')).toHaveText('Sped up: an extra transaction (9b5c4e3a…8e0d2c4b) pays 381 sats so both pay 1 sat/vB together. The funding itself did not change.');
  // a second speed-up is offered: it would replace the extra transaction, never the funding
  await expect(page.locator('#waiting').getByRole('button', { name: 'Speed up more' })).toHaveCount(1);
  expect(posts).toHaveLength(1);
  expect(posts[0]).toMatchObject({ preview_id: 'pv_s15_1000', confirm_fee_sat: 381 });
  // recorded, with its saved copy
  await page.goto(fake.url + '#/activity');
  const e = page.locator('#activity li[data-kind="funding_speed_up"]');
  await expect(e).toContainText('Funding fee raised');
  await expect(e).toContainText('decided by you');
  await e.getByRole('link', { name: 'The saved copy' }).click();
  await expect(page.locator('#saved-spend')).toContainText('Fee: 381 sats');
});

test('host: no handle says so and offers no button; then the spend-back, sent and done, recorded', async ({ page }, info) => {
  await start(page, info, ['host-funding', 'speed-up-handle none']);
  await page.goto(fake.url + '#/host/lobby/lob_4c08');
  await expect(page.locator('#no-handle')).toHaveText('This funding cannot be sped up: it has no change Gazpacho can spend. It confirms when fees fall; if not by the deadline, the lobby ends, the members are released and the coins come back to this wallet.');
  await expect(page.locator('#waiting').getByRole('button', { name: 'Speed up' })).toHaveCount(0);
  await fake.cmd('funding-wait spend-back');
  await expect(page.locator('#waiting')).toContainText('The deadline passed. Gazpacho sent the spend-back (8a4b3d2f…7d9c1b3a); it is not confirmed yet. The lobby has not ended until it is.');
  await fake.cmd('funding-wait spent-back');
  await expect(page.locator('#waiting')).toContainText('Funding not confirmed by the deadline. Gazpacho spent its coins back to this wallet (8a4b3d2f…7d9c1b3a). The lobby ended; nothing was signed again.');
  await page.goto(fake.url + '#/activity');
  const e = page.locator('#activity li[data-kind="funding_spent_back"]');
  await expect(e).toContainText('decided by the app, by itself, under the funding deadline');
  await e.getByRole('link', { name: 'The saved copy' }).click();
  await expect(page.locator('#saved-spend')).toContainText('To: this wallet, address index 13');
});

test('member: the waiting status with its date, no button, and "you put in nothing"', async ({ page }, info) => {
  await start(page, info, ['member-funding', 'funding-wait amber']);
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  const w = page.locator('#funding-waiting');
  await expect(w).toContainText('Waiting for the funding transaction. If it does not confirm by Thu 12 Nov, about 00:00 (block 330,461), the lobby ends and you are released. You put in nothing and need do nothing.');
  // 15.7.1: never a silent wait: how long, which funding, and that a speed-up changes nothing the member signed
  await expect(page.locator('#funding-facts')).toHaveText('Waited 12 blocks, not yet confirmed; funding 9f1c2a7e…bbaa9988. It is slow: the host can speed it up by adding a transaction that pays more. The funding itself never changes, so what you signed still holds.');
  await expect(w.getByRole('button')).toHaveCount(0);
  await fake.cmd('funding-wait spend-back');
  await expect(w).toHaveText('The host\'s funding did not confirm in time and is being replaced by the host\'s spend-back. Until one of them confirms, the lobby has not ended. You put in nothing.');
  await fake.cmd('funding-wait spent-back');
  await expect(w).toHaveText('The funding never confirmed in time. You were released. Gazpacho keeps watching in case it still appears.');
});

test('the host setting: speeding up a stuck funding, saved for the next funding', async ({ page }, info) => {
  await start(page, info);
  await page.goto(fake.url + '#/settings');
  const box = page.locator('#hosting-setup');
  await expect(page.getByLabel('Keep change to speed up a funding')).toHaveValue('auto');
  await page.getByLabel('Keep change to speed up a funding').selectOption('never');
  await box.getByRole('button', { name: 'Save' }).click();
  await expect(page.locator('#toasts')).toContainText('Saved. It applies to the next funding.');
  await page.reload();
  await expect(page.getByLabel('Keep change to speed up a funding')).toHaveValue('never');
});
