// SPDX-License-Identifier: MIT
// Slice 1.5: a member leaves a factory alone (spec/local-api.md 16.3; UX plan
// SC-7, SC-8): the preview says nothing of the member's is inside and that
// waiting is cheaper, the confirm is kind A (the password is checked before
// anything is sent), then each step to buried, late and outbid; every way the
// exit engine can end it (ended_how), and at_risk (second review of #198, M1),
// with the fake answering exit_progress in the program's own shape and names
// (ports/api/exit_names.c); the fee said from the fee (M4); an expired preview
// shown new (L2). Against the fake backend's Slice 1.5 scene. TEST ONLY.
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
  await expect(page.locator('#leave-what')).toHaveText('You can leave without the host and without the other members. It puts your part of the factory on chain: ' +
    '4 transactions, one per block, done by Wed 11 Nov, about 22:20 (block 330,441). The fees come from small outputs the tree keeps for them; you pay nothing. ' +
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
  // SC-8: nothing to do, the steps as the engine reports them (each with its txid), and what is left
  const card = page.locator('#leaving');
  await expect(card).toHaveAttribute('data-at-risk', 'false');
  await expect(card).toContainText('Nothing to do. Keep the app running; the next step goes out by itself.');
  await expect(card).not.toContainText('started');            // the program does not say who started it
  const steps = page.locator('#leave-steps li');
  await expect(steps).toHaveCount(4);
  await expect(steps.nth(0)).toHaveAttribute('data-state', 'sent');
  await expect(steps.nth(0)).toHaveText('Opens the tree · sent, not confirmed yet · 0f3a2c1e…6c8b0a2f');
  await expect(steps.nth(1)).toHaveAttribute('data-state', 'waiting');
  await expect(steps.nth(1)).toContainText('Opens the tree · waits until the step before is confirmed');
  await expect(steps.nth(2)).toHaveAttribute('data-state', 'pending');
  await expect(steps.nth(3)).toHaveText(/^Your leaf · not reached yet · 3f3a2c1e…6c8b0a2f$/);
  await expect(page.locator('#leave-left')).toHaveText('4 steps not confirmed yet; at least 4 blocks to go.');
  // late, then outbid: at risk, in words
  await fake.cmd('leave-late');
  await expect(page.locator('#alerts [data-code="exit_step_late"]')).toContainText('Leaving a factory is behind: a step is not confirmed by its date. Keep the app running; Gazpacho sends it again each block.');
  await fake.cmd('leave-outbid');
  await expect(page.locator('#alerts [data-code="exit_step_held_back"]')).toContainText('Someone else attached a higher fee to a step of your leaving. Gazpacho cannot outbid it; the step confirms when they pay.');
  await fake.cmd('leave-step');                                 // step 0 confirmed, step 1 sent
  await expect(steps.nth(0)).toHaveAttribute('data-state', 'confirmed');
  await expect(steps.nth(1)).toHaveAttribute('data-state', 'sent');
  await expect(page.locator('#leave-left')).toHaveText('3 steps not confirmed yet; at least 3 blocks to go.');
  for (let i = 0; i < 5; i++) await fake.cmd('leave-step');      // the last step buried: the engine's tree_path_done
  await expect(page.locator('#factory')).toHaveAttribute('data-state', 'ended');
  await expect(page.locator('#factory')).toContainText('Ended Wed 11 Nov 2026: you left alone. Your branch is on chain: every step of it is buried.');
  await expect(card).toHaveAttribute('data-ended', 'tree_path_done');
  await expect(card).toContainText('Done. Your branch is on chain: every step of it is buried. This factory shows as Ended.');
  await expect(page.locator('#leave-steps li[data-state="buried"]')).toHaveCount(4);
  await expect(page.locator('#leave-left')).toHaveCount(0);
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

// The engine's other endings (spec/exit.md 6.8): never "on chain" unless every step is buried.
async function startLeaving(page, info, lines = []) {
  await start(page, info, lines);
  await page.goto(fake.url + '#/factory/fac_m015/leave');
  await expect(page.locator('#leave')).toHaveAttribute('data-preview', 'pv_l15_1');
  await page.getByRole('button', { name: 'Leave this factory alone' }).click();
  await password(page);
  await expect(page.locator('#factory')).toHaveAttribute('data-state', 'exiting');
}

test('the host\'s take-back confirms first: ended, and the branch is not said to be on chain', async ({ page }, info) => {
  await startLeaving(page, info);
  await fake.cmd('leave-step');
  await fake.cmd('leave-end host_timeout');
  const card = page.locator('#leaving');
  await expect(card).toHaveAttribute('data-ended', 'host_timeout');
  await expect(card).toContainText('Ended before your branch went on chain. Your host\'s take-back of the factory\'s coins confirmed first, so the rest of your branch never will. Nothing of yours was inside, so nothing was lost.');
  await expect(page.locator('#factory')).not.toContainText('Your branch is on chain');
  await expect(page.locator('#factory')).not.toContainText('Done.');
  await expect(page.locator('#leave-steps li[data-state="buried"]')).toHaveCount(0);
  await expect(page.locator('#leave-steps li[data-state="confirmed"]')).toHaveCount(1);
  await expect(page.locator('#factory')).toContainText('Ended Wed 11 Nov 2026: your host took back the factory\'s coins at its end date.');
  await expect(page.locator('#factory')).not.toContainText('unknown state');
});

test('at risk: an unexplained spend of the branch is said, in its tier, and then the exit that stops on it', async ({ page }, info) => {
  await startLeaving(page, info);
  await fake.cmd('leave-at-risk');
  const card = page.locator('#leaving');
  await expect(card).toHaveAttribute('data-at-risk', 'true');
  await expect(page.locator('#leave-at-risk')).toHaveText('At risk: a transaction Gazpacho did not make spent part of your branch. Keep the app running and ask for help.');
  await expect(card).not.toContainText('Nothing to do');
  await expect(page.locator('#alerts [data-code="unexplained_spend"]')).toContainText('At risk: A transaction Gazpacho did not make spent part of a factory you are leaving.');
  await page.goto(fake.url + '#/');
  await expect(page.locator('#todo li[data-code="unexplained_spend"]')).toContainText('At risk');
  await expect(page.locator('#todo')).not.toContainText('unknown state');
  await fake.cmd('leave-end unexplained_spend');
  await page.goto(fake.url + '#/factory/fac_m015');
  await expect(card).toHaveAttribute('data-ended', 'unexplained_spend');
  await expect(card).toContainText('Stopped. A transaction Gazpacho did not make spent part of your branch, so leaving cannot go on. Ask for help.');
  await expect(card).not.toContainText('on chain:');
  await expect(page.locator('#factory')).toContainText('Ended Wed 11 Nov 2026: a transaction Gazpacho did not make spent part of the factory\'s tree. Ask for help.');
});

test('the funding spent elsewhere ends it too, in words', async ({ page }, info) => {
  await startLeaving(page, info);
  await fake.cmd('leave-end funding_spent_elsewhere');
  await expect(page.locator('#leaving')).toHaveAttribute('data-ended', 'funding_spent_elsewhere');
  await expect(page.locator('#leaving')).toContainText('Stopped. The factory\'s funding was spent by something other than its tree, so your branch cannot go on chain.');
  await expect(page.locator('#factory')).not.toContainText('unknown state');
});

test('the cost follows the fee: nothing inside but a fee to pay says the fee, never "you pay nothing"', async ({ page }, info) => {
  await start(page, info, ['leave-fee 450']);
  await page.goto(fake.url + '#/factory/fac_m015/leave');
  const pv = page.locator('#leave');
  await expect(pv.locator('.lead')).toHaveText('Leaving gets you nothing back: nothing of yours is inside. It costs about 450 sats in fees.');
  await expect(pv).not.toContainText('you pay nothing');
  await expect(page.locator('#leave-what')).not.toContainText('fee estimate is 0');
});

test('a preview that expired at the confirm is shown new, said so, and the old one is never sent again', async ({ page }, info) => {
  await start(page, info);
  const sent = [];
  page.on('request', (r) => { if (r.method() === 'POST' && /leave-alone$/.test(new URL(r.url()).pathname)) sent.push(r.postDataJSON().preview_id); });
  await page.goto(fake.url + '#/factory/fac_m015/leave');
  await expect(page.locator('#leave')).toHaveAttribute('data-preview', 'pv_l15_1');
  await fake.cmd('leave-expire');                                // a new block: the plan on screen is old
  await page.getByRole('button', { name: 'Leave this factory alone' }).click();
  await password(page);
  await expect(page.locator('#leave')).toHaveAttribute('data-preview', 'pv_l15_3');
  await expect(page.locator('#leave')).toContainText('The plan changed. Here is the new one.');
  await page.getByRole('button', { name: 'Leave this factory alone' }).click();
  await password(page);
  await expect(page.locator('#factory')).toHaveAttribute('data-state', 'exiting');
  expect(sent).toEqual(['pv_l15_1', 'pv_l15_3']);
});

// Design 2's endings (spec/exit.md 6.8; local-api.md 16.1's names): each has words on the card and on the
// factory screen, never "unknown", each at its alarm level (the words are tentative, listed for the owner in #198).
// [card class, card text, screen class, screen text]
const DESIGN2 = {
  all_signed_close: ['ok', 'Ended before your branch went on chain. Everyone signed one closing transaction, and it is buried. Leaving is no longer needed.',
    'ok', 'everyone signed one closing transaction, and it is buried.'],
  moved: ['ok', 'Ended before your branch went on chain. The factory\'s coins moved to a new factory, and the move is buried.',
    'ok', 'its coins moved to a new factory, and the move is buried.'],
  left_alone: ['ok', 'Done. Your branch is on chain: every step of it is buried. This factory shows as Ended.',
    'ok', 'you left alone. Your branch is on chain: every step of it is buried.'],
  // spec/exit.md H6, path H-1; local-api.md 11.4 forced_by_host: this member's channel, not the whole tree
  forced_by_host: ['', 'Ended. Before the end date, your host closed your channel on its own, with its latest state, and that is buried. Your balance waits in an output only you can spend.',
    '', 'before the end date, your host closed your channel on its own, with its latest state, and that is buried. Your balance waits in an output only you can spend.'],
  paid_at_end_date: ['', 'Ended. The factory reached its end date, and its payouts are buried.',
    '', 'it reached its end date, and its payouts are buried.'],
  distribution_paid: ['', 'Ended. The payout transaction everyone signed is buried.',
    '', 'the payout transaction everyone signed is buried.'],
  // H-2: it pays the member at least their balance, so no alarm
  host_commitment_after_end: ['', 'Ended. After the end date, your host closed your channel with its latest state, and that is buried.',
    '', 'after the end date, your host closed your channel with its latest state, and that is buried.'],
  // O-1, the member's case: the member's wallet takes the coins (kept at warn: see the PR's [UNCLEAR])
  penalty_taken: ['warn', 'Ended. Your host put an old state of your channel on chain, and your wallet took its coins as the penalty; that is buried.',
    'warn', 'your host put an old state of your channel on chain, and your wallet took its coins as the penalty; that is buried.'],
  void_funding: ['bad', 'Stopped. A coin that funded the factory was spent elsewhere and that is buried, so the tree can never be used.',
    'bad', 'a coin that funded it was spent elsewhere and that is buried, so its tree can never be used.'],
  mixed: ['', 'Ended. The factory\'s coins were paid out in more than one way; each is buried.',
    '', 'its coins were paid out in more than one way; each is buried.'],
};
const LEVELS = ['ok', 'warn', 'bad'];
async function level(notice, want) {
  for (const l of LEVELS) {
    if (l === want) await expect(notice).toHaveClass(new RegExp('\\b' + l + '\\b'));
    else await expect(notice).not.toHaveClass(new RegExp('\\b' + l + '\\b'));
  }
}
test('every design-2 ending has its words and alarm level on the leave card and the factory screen', async ({ page }, info) => {
  test.setTimeout(150000);
  for (const [how, [cardLevel, card, screenLevel, screen]] of Object.entries(DESIGN2)) {
    await startLeaving(page, info);
    await fake.cmd('leave-end ' + how);
    const c = page.locator('#leaving');
    await expect(c).toHaveAttribute('data-ended', how);
    const cn = c.locator('.notice').first();
    await expect(cn).toHaveText(card);
    await level(cn, cardLevel);
    const sn = page.locator('#factory .notice').filter({ hasText: /^Ended Wed 11 Nov 2026:/ });
    await expect(sn).toHaveText('Ended Wed 11 Nov 2026: ' + screen);
    await level(sn, screenLevel);
    await expect(page.locator('#factory')).not.toContainText(/unknown state|cannot say how|whole tree/);
    fake.stop();
    fake = null;
  }
});
