// SPDX-License-Identifier: MIT
// Slice 1.5 on Home and in Activity (UX plan SC-1, SC-12; owner decisions
// Q10 and Q11, rows 235 and 236): the card "What the app will do by itself",
// dates first, the host's acts apart, Recover now and Leave now; the
// attention items the audit found without words; the notification that
// names nothing; and Activity's "Done by the app alone", who decided and the
// mark of an entry written while locked. Against the fake. TEST ONLY.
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

test('nothing armed: the plain empty state', async ({ page }, info) => {
  await start(page, info);
  await expect(page.locator('#auto-none')).toHaveText('Nothing is planned. The app does nothing by itself until you join or host a lobby.');
  await expect(page.locator('#auto-app li, #auto-host li')).toHaveCount(0);
});

test('a program without the schedule: the card says so and promises nothing', async ({ page }, info) => {
  await start(page, info, ['s15', 'schedule-off']);
  await expect(page.locator('#auto')).toContainText('This build of the program does not list what it will do by itself yet.');
  await expect(page.locator('#auto li')).toHaveCount(0);
});

test('a member in a lobby: the signing at its start, the earlier end of the date, and its condition', async ({ page }, info) => {
  await start(page, info, ['member-joined']);
  const li = page.locator('#auto-app li[data-act="sign_at_start"]');
  await expect(li).toHaveText(/^Wed 11 Nov, about 23:00 \(block 330,449\) · Sign for the lobby you joined when it starts\. Only if the terms still match what you joined\. Open the lobby$/);
});

test('host and member factories: the app\'s own act with Recover now; the host\'s act listed apart with Leave now', async ({ page }, info) => {
  await start(page, info, ['s15', 'host-funding']);
  const mine = page.locator('#auto-app li');
  // soonest first: the spend-back's deadline (a date to act by: the earlier end), then the recovery (a "from" date: the later end)
  await expect(mine).toHaveCount(2);
  await expect(mine.nth(0)).toHaveText('Thu 12 Nov, about 00:45 (block 330,470) · If the funding is not confirmed by then, spend its coins back to this wallet, so the lobby ends. While the program is unlocked. Open the lobby');
  await expect(mine.nth(1)).toHaveText('Sun 20 Dec, about 20:30 (block 334,175) · Take back the factory\'s coins, about 82,528 sats. While the program is unlocked. Recover now');
  // dates first: the date comes before the block in every line
  for (const t of await mine.allTextContents()) expect(t.indexOf('about')).toBeLessThan(t.indexOf('block'));
  const host = page.locator('#auto-host li');
  await expect(page.locator('#auto')).toContainText('What your host should do');
  await expect(host).toHaveCount(1);
  await expect(host.nth(0)).toHaveText('Sun 20 Dec, about 20:30 (block 334,175) · Your host takes back this factory\'s coins. Nothing of yours is inside. Leave now');
  await host.getByRole('link', { name: 'Leave now' }).click();
  await expect(page.locator('#leave')).toHaveAttribute('data-preview', 'pv_l15_1');
  await page.goto(fake.url + '#/');
  await page.locator('#auto-app').getByRole('link', { name: 'Recover now' }).click();
  await expect(page.locator('#recover')).toHaveAttribute('data-preview', 'pv_r15_1');
});

const WORDS = [
  ['lobby_starts_soon', 'Heads-up', 'A lobby you are in starts soon. If your seat is locked, mark ready again with your password before it starts.'],
  ['watch_dropped', 'Important', 'Gazpacho stopped watching a lobby that never funded, to make room for newer ones. Nothing of yours was in it.'],
  ['watch_budget_full', 'Important', 'Gazpacho is watching as many lobbies as it can, so it did not take part in a new one. Nothing was signed.'],
  ['funding_unwatched', 'Important', 'A factory you signed is not being watched for its funding. Gazpacho signs nothing more for it until it is.'],
  ['host_sweep_below_floor', 'Important', 'Every chain server refused to relay the take-back of some outputs at their fee. They are held. Release them at a higher rate.'],
  ['host_recovery_held', 'Important', 'Some outputs of a factory you host are not taken back, because a member below them is owed.'],
  ['host_recovery_unplanned', 'At risk', 'A factory you host went live without a recovery plan. Gazpacho cannot take back its coins by itself. Ask for help before the end date.'],
  ['forcing_announced', 'Important', 'says it will close your channel there itself, on the chain. This is only what the host says.'],
];
test('the attention items the audit found without words, each in its tier with plain words', async ({ page }, info) => {
  await start(page, info, ['s15', ...WORDS.map((w) => 'attention ' + w[0])]);
  for (const [code, tier, words] of WORDS) {
    const li = page.locator(`#todo li[data-code="${code}"]`);
    await expect(li).toContainText(tier);
    await expect(li).toContainText(words);
    await expect(li).not.toContainText('unknown state');
  }
  await expect(page.locator('#todo li[data-code="lobby_starts_soon"]').getByRole('link', { name: 'Open the lobby' })).toBeVisible();
  await expect(page.locator('#todo li[data-code="host_recovery_held"]').getByRole('link', { name: 'Open the factory' })).toHaveAttribute('href', '#/factory/fac_h015');
  await expect(page.locator('#alerts [data-code="host_recovery_unplanned"]')).toBeVisible();
});

test('a notification while the page is in the background says only "Gazpacho needs you: open it"', async ({ page }, info) => {
  await page.addInitScript(() => {
    window.__notes = [];
    window.Notification = function (title, opts) { window.__notes.push({ title, opts: opts === undefined ? null : opts }); };
    window.Notification.permission = 'granted';
    window.Notification.requestPermission = () => Promise.resolve('granted');
    Object.defineProperty(document, 'visibilityState', { get: () => 'hidden' });
  });
  await start(page, info, ['s15']);
  await page.goto(fake.url + '#/settings');
  await expect(page.locator('#notify')).toContainText('It says only "Gazpacho needs you: open it": no amount, address, factory or host');
  await expect(page.locator('#notify-state')).toHaveText('On for this browser.');
  // an item to act on appears: one notification, with no other text
  await fake.cmd('attention host_recovery_unplanned');
  await expect.poll(() => page.evaluate(() => window.__notes.length)).toBe(1);
  expect(await page.evaluate(() => window.__notes)).toEqual([{ title: 'Gazpacho needs you: open it', opts: null }]);
  // the same at-risk item again is not a new one
  await fake.cmd('attention host_recovery_unplanned');
  await page.waitForTimeout(800);
  expect(await page.evaluate(() => window.__notes.length)).toBe(1);
  // a second, different at-risk item is: one more notification, the same text
  await fake.cmd('leave-at-risk');
  await expect.poll(() => page.evaluate(() => window.__notes.length)).toBe(2);
  expect(await page.evaluate(() => window.__notes[1])).toEqual({ title: 'Gazpacho needs you: open it', opts: null });
});

test('Activity: who decided, "Done by the app alone" keeps the watcher and a tower, and a locked report is marked unchecked', async ({ page }, info) => {
  await start(page, info, ['s15', 'recover-auto']);
  await page.goto(fake.url + '#/activity');
  const watcher = page.locator('#activity li[data-kind="old_state_answered"]');
  await expect(watcher).toContainText('decided by the watcher, while locked');
  await expect(watcher.locator('[data-mark="locked"]')).toHaveText('Reported while locked, not yet checked on chain. Not shown as fact until Gazpacho finds the transaction.');
  await expect(page.locator('#activity li[data-kind="wallet_created"]')).toHaveCount(1);
  await page.getByRole('link', { name: 'Done by the app alone' }).click();
  await expect(page.locator('#activity li[data-kind="old_state_answered"]')).toHaveCount(1);
  await expect(page.locator('#activity li[data-kind="lobby_dropped_for_room"]')).toContainText('decided by the app, by itself, under the watch budget');
  await expect(page.locator('#activity li[data-kind="host_recovery_started"]')).toContainText('It started by itself at the factory\'s timeout.');
  await expect(page.locator('#activity li[data-who="you"]')).toHaveCount(0);
  await expect(page.locator('#activity li[data-kind="wallet_created"]')).toHaveCount(0);
});

test('Q10: a report written while locked and not yet checked on chain shows no amount and no saved copy as fact', async ({ page }, info) => {
  await start(page, info, ['s15']);
  await page.goto(fake.url + '#/activity');
  const e = page.locator('#activity li[data-kind="host_recovery_swept"][data-who="the_watcher"]');
  await expect(e.locator('[data-mark="locked"]')).toHaveText('Reported while locked, not yet checked on chain. Not shown as fact until Gazpacho finds the transaction.');
  await expect(e.locator('b')).toHaveText('Reported while locked: coins taken back');   // what was reported, not what happened
  await expect(e).not.toContainText('77,777');
  await expect(e).not.toContainText('back in this wallet');
  await expect(e.getByRole('link', { name: 'The saved copy' })).toHaveCount(0);
  // even at its own address: the mark, and no transaction, amount or "it never changes"
  await page.goto(fake.url + '#/activity/act_1533');
  await expect(page.locator('h1')).toHaveText('Reported while locked: coins taken back');
  await expect(page.locator('#saved-unchecked')).toHaveText('Its saved copy is shown once Gazpacho finds the transaction on chain.');
  await expect(page.locator('#saved-spend')).toHaveCount(0);
  await expect(page.locator('main')).not.toContainText('77,777');
  await expect(page.locator('main')).not.toContainText('It never changes');
  await expect(page.locator('main [data-mark="locked"]')).toBeVisible();
});
