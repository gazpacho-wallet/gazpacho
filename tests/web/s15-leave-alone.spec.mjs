// SPDX-License-Identifier: MIT
// Slice 1.5: a member leaves a factory alone (spec/local-api.md 16.3; UX plan
// SC-7, SC-8): the preview says nothing of the member's is inside and that
// waiting is cheaper, the confirm is kind A (the password is checked before
// anything is sent), then each step to buried, late and outbid. Against the
// fake backend's Slice 1.5 scene. TEST ONLY.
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

async function password(page, pass = PASS) {
  await page.waitForTimeout(1100); // one password attempt a second (4.3)
  await page.locator('dialog').getByLabel('Password', { exact: true }).fill(pass);
  await page.locator('dialog').getByRole('button', { name: 'Leave alone' }).click();
}

test('the preview, a wrong password that starts nothing, the confirm, and every step to done', async ({ page }, info) => {
  await start(page, info);
  await page.goto(fake.url + '#/factory/fac_m015');
  await page.locator('#leave-alone').click();
  const pv = page.locator('#leave');
  await expect(pv).toHaveAttribute('data-preview', 'pv_l15_1');
  // SC-7: it leads with nothing back, and the cheaper way above the button
  await expect(pv.locator('.lead')).toHaveText('Leaving gets you nothing back: nothing of yours is inside.');
  await expect(pv).toContainText('Cheaper: wait. At the end your host takes back its coins and you need do nothing.');
  await expect(page.locator('#leave-what')).toHaveText('You can leave without the host and without the other members. It puts your branch of the tree on chain: ' +
    '4 transactions, one per block, done by Wed 11 Nov, about 22:20 (block 330,441). Fees are paid from the tree\'s own anchors; you pay nothing. ' +
    'Other members under your branch (3) can then no longer move with the group.');
  await expect(pv).toContainText('This cannot be undone once the first transaction is sent.');
  // kind A: a wrong password is refused, and nothing starts
  await page.getByRole('button', { name: 'Leave this factory alone' }).click();
  await password(page, 'not the password');
  await expect(page.locator('dialog [data-code="wrong_passphrase"]')).toBeVisible();
  await page.locator('dialog').getByRole('button', { name: 'Cancel' }).click();
  await page.goto(fake.url + '#/factory/fac_m015');
  await expect(page.locator('#factory')).toHaveAttribute('data-state', 'live');
  await expect(page.locator('#leaving')).toHaveCount(0);
  // the right password: it starts
  await page.goto(fake.url + '#/factory/fac_m015/leave');
  await expect(page.locator('#leave')).toHaveAttribute('data-preview', 'pv_l15_2');
  await page.getByRole('button', { name: 'Leave this factory alone' }).click();
  await password(page);
  await expect(page.locator('#factory')).toHaveAttribute('data-state', 'exiting');
  // SC-8: who started it, nothing to do, the steps
  const card = page.locator('#leaving');
  await expect(card).toContainText('You started this.');
  await expect(card).toContainText('Nothing to do. Keep the app running; the next step goes out by itself.');
  const steps = page.locator('#leave-steps li');
  await expect(steps).toHaveCount(4);
  await expect(steps.nth(0)).toHaveAttribute('data-state', 'sent');
  await expect(steps.nth(1)).toHaveAttribute('data-state', 'waiting');
  await expect(steps.nth(1)).toContainText('waits until the step before is confirmed · next: Wed 11 Nov, about 22:10 (block 330,439)');
  // late, then outbid: at risk, in words
  await fake.cmd('leave-late');
  await expect(page.locator('#alerts [data-code="exit_step_late"]')).toContainText('Leaving a factory is behind: a step is not confirmed by its date. Keep the app running; Gazpacho sends it again each block.');
  await fake.cmd('leave-outbid');
  await expect(page.locator('#alerts [data-code="exit_step_held_back"]')).toContainText('Someone else attached a higher fee to a step of your leaving. Gazpacho cannot outbid it; the step confirms when they pay.');
  for (let i = 0; i < 8; i++) await fake.cmd('leave-step');
  await expect(page.locator('#factory')).toHaveAttribute('data-state', 'ended');
  await expect(page.locator('#factory')).toContainText('Ended Wed 11 Nov 2026: you left alone. Your branch is on chain.');
  await expect(page.locator('#leaving')).toContainText('Done. Your branch is on chain. This factory shows as Ended.');
  await expect(page.locator('#leave-steps li[data-state="buried"]')).toHaveCount(4);
  await expect(page.locator('#alerts [data-code^="exit_step"]')).toHaveCount(0);
  await page.goto(fake.url + '#/activity');
  await expect(page.locator('#activity li[data-kind="leave_alone_started"]')).toContainText('decided by you');
  await expect(page.locator('#activity li[data-kind="leave_alone_done"]')).toContainText('Leaving alone: done');
});

test('the preview\'s refusals: a factory you host, one already leaving, a restore', async ({ page }, info) => {
  await start(page, info);
  await page.goto(fake.url + '#/factory/fac_h015/leave');
  await expect(page.locator('#leave [data-code="host_factory"]')).toHaveText('You host this factory. Use Recover instead.');
  await fake.cmd('leave-next wallet_restoring');
  await page.goto(fake.url + '#/factory/fac_m015/leave');
  await expect(page.locator('#leave [data-code="wallet_restoring"]')).toHaveText('Wait until the restore has finished.');
  await page.goto(fake.url + '#/factory/fac_e015/leave');
  await expect(page.locator('#leave [data-code="already_exiting"]')).toHaveText('Leaving this factory has already started.');
  await expect(page.getByRole('link', { name: 'See the steps' })).toBeVisible();
  await expect(page.getByRole('button', { name: 'Leave this factory alone' })).toHaveCount(0);
});
