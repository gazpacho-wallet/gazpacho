// SPDX-License-Identifier: MIT
// The Slice 1 flows through the interface, against the fake backend's story:
// conditions, finding and joining a lobby, the waiting view, the signing
// moment and its refusals, the live factory, hosting, and the error states
// (node busy, the chain view in doubt, the stream dropping). TEST ONLY.
import { test, expect, startFake, startTunnel, allow, signIn, openChips, FAKE, PASS, HOST_KEY } from './helpers.mjs';

test.skip(!FAKE, 'GZ_API_FAKE is not set');

let fake;
test.afterEach(() => fake && fake.stop());
async function start(info, args) {
  fake = await startFake({ locked: true, args });
  allow(info, fake);
}

// Under at_join (14.3), the default, joining ready carries the passphrase.
async function joinClick(page) {
  await page.waitForTimeout(1100); // one passphrase attempt a second (4.3)
  await page.locator('#join').click();
  await page.locator('dialog').getByLabel('Password', { exact: true }).fill(PASS);
  await page.locator('dialog').getByRole('button', { name: 'Join', exact: true }).click();
}

// "I am ready" asks for the passphrase in a dialog (14.3 interface rule 2).
async function readyAgain(page) {
  await page.locator('#ready-toggle').click();
  await page.waitForTimeout(1100);
  await page.locator('dialog').getByLabel('Password', { exact: true }).fill(PASS);
  await page.locator('dialog').getByRole('button', { name: 'Mark ready' }).click();
}

async function join(page) {
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await joinClick(page);
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'ready');
}

// Two live redraws can end in the wrong order: the older one's requests come
// back last, and its page is thrown away. The message must not go with it.
test('the outcome of asking a host stays on screen when an older redraw ends after a newer one', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  await page.goto(fake.url + '#/lobbies');
  await page.getByLabel('Add a host by its address').fill(HOST_KEY + '@tomato.example:9735');
  await page.getByRole('button', { name: 'Ask this host' }).click();
  const note = page.locator('#query-note');
  await expect(note).toContainText('The host answered. 2 lobbies found.');

  let hold = true, release;
  const held = new Promise((ok) => { release = ok; });
  let reached;
  const waiting = new Promise((ok) => { reached = ok; });
  await page.route(/\/api\/v1\/lobbies\?/, async (r) => {
    if (hold) { hold = false; reached(); await held; }
    await r.continue();
  });
  await page.evaluate(() => window.gz.app.redraw());           // the older redraw: its list is held back
  await waiting;
  await note.evaluate((n) => n.setAttribute('data-before', ''));
  await page.evaluate(() => window.gz.app.redraw());           // the newer one ends first
  await expect(page.locator('#query-note[data-before]')).toHaveCount(0);
  await expect(note).toContainText('The host answered. 2 lobbies found.');
  const late = page.waitForResponse(/\/api\/v1\/lobbies\?/);
  release();
  await (await late).finished();
  await page.waitForTimeout(300);                              // the older page is built, then dropped
  await expect(note).toContainText('The host answered. 2 lobbies found.');
});

// A second question that fails: a redraw keeps its error, and the first
// question's answer does not come back in its place.
test('the error of a second question to a host is not replaced by the first one\'s answer', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  await page.goto(fake.url + '#/lobbies');
  const note = page.locator('#query-note');
  await page.getByLabel('Add a host by its address').fill(HOST_KEY + '@tomato.example:9735');
  await page.getByRole('button', { name: 'Ask this host' }).click();
  await expect(note).toContainText('The host answered. 2 lobbies found.');
  await page.getByLabel('Add a host by its address').fill('not a host');
  await page.getByRole('button', { name: 'Ask this host' }).click();
  await expect(note.locator('[data-code="bad_host_address"]')).toBeVisible();
  await note.evaluate((n) => n.setAttribute('data-before', ''));
  await page.evaluate(() => window.gz.app.redraw());
  await expect(page.locator('#query-note[data-before]')).toHaveCount(0);
  await expect(note.locator('[data-code="bad_host_address"]')).toBeVisible();
  await expect(note).not.toContainText('The host answered.');
});

test('find a host by its address, read the terms and the fit, join, wait, sign, funding, live', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  let alerts = 0;
  page.on('dialog', (d) => { alerts++; d.dismiss(); });

  // Lobbies: a wrong address, then the host's
  await page.goto(fake.url + '#/lobbies');
  await page.getByLabel('Add a host by its address').fill('not a host');
  await page.getByRole('button', { name: 'Ask this host' }).click();
  await expect(page.locator('[data-code="bad_host_address"]')).toBeVisible();
  await page.getByLabel('Add a host by its address').fill(HOST_KEY + '@tomato.example:9735');
  await page.getByRole('button', { name: 'Ask this host' }).click();
  await expect(page.locator('#query-note')).toContainText('The host answered. 2 lobbies found.');
  // fits first; the other with both numbers; text written by a host is shown as text
  await expect(page.locator('#lobbies-fit li')).toHaveCount(1);
  await expect(page.locator('#lobbies-fit')).toContainText('Tomato Garden, daily factory');
  const rest = page.locator('#lobbies-rest li');
  await expect(rest).toHaveCount(1);
  await expect(rest).toContainText('Basil Corner <script>alert(1)</script>');
  await expect(rest).toContainText('Does not fit your conditions.');
  await expect(rest).toContainText('Joining fee: the lobby offers 3,000 to 5,000 (now 4,000); your limit is 2,000.');
  expect(alerts).toBe(0);
  expect(await page.locator('main script, main a[href^="javascript"]').count()).toBe(0);

  // a lobby that does not fit: Join is off, with the reason
  await rest.getByRole('link').first().click();
  await expect(page.locator('#join')).toBeDisabled();
  await expect(page.locator('#review')).toContainText('Join is off: this lobby does not fit your conditions.');
  await expect(page.locator('#review')).toContainText('your limit is 2,000');

  // the one that fits: sealed terms in the host's voice, the fit check, consent, join
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await expect(page.locator('.sealed')).toContainText('Set and signed by host');
  await expect(page.locator('.sealed')).toContainText('signature checked by this app');
  await expect(page.locator('.sealed')).toContainText('<b>no</b> markup is ever rendered');
  await expect(page.locator('.sealed input, .sealed button')).toHaveCount(0);
  await expect(page.locator('table.fit caption')).toContainText('Fits your conditions');
  await expect(page.locator('#review')).toContainText('Joining is your consent.');
  await joinClick(page);
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'ready');
  await expect(page.locator('#seat-line')).toContainText('You are counted.');
  await expect(page.locator('#counts')).toContainText('30 ready of 50');
  await expect(page.locator('#doing')).toContainText('In a lobby: 30 of 50 ready.');
  await expect(page.locator('#waiting .dates')).toContainText('At zero it starts if enough are ready, or is cancelled');

  // not ready, ready again
  await page.locator('#ready-toggle').click();
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'joined_not_ready');
  await expect(page.locator('#doing')).toContainText('In a lobby, not ready.');
  await readyAgain(page);
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'ready');

  // the start, live, with no click: ready check, the signing moment, funding, live
  await fake.cmd('step');
  await expect(page.locator('#lobby')).toHaveAttribute('data-stage', 'ready_check');
  await expect(page.locator('#doing')).toContainText('Ready check.');
  await expect(page.locator('#leave')).toHaveCount(0);
  await fake.cmd('step');
  await expect(page.locator('#lobby')).toHaveAttribute('data-stage', 'signing');
  await expect(page.locator('#doing')).toContainText('Signing. Keep the app open.');
  await expect(page.locator('#checks li')).toHaveCount(4);
  await expect(page.locator('#checks li[data-ok="no"]')).toHaveCount(0);
  await fake.cmd('step');
  await fake.cmd('step');
  await expect(page.locator('#round-state')).toContainText('Signatures sent. 11 of 17 signatures.');
  // conditions cannot change during the seconds of signing
  await fake.cmd('step');
  await expect(page.locator('#lobby')).toHaveAttribute('data-stage', 'funding');
  await expect(page.locator('#doing')).toContainText("Signed. Waiting for the host's funding: 0 of 3 confirmations. Not live yet.");
  await expect(page.locator('#funding')).toContainText('0 of 3');
  await expect(page.locator('#funding')).toContainText('Not live until it has them all.');

  // the factory: not live while the funding confirms
  await page.locator('#funding').getByRole('link', { name: 'Open the factory' }).click();
  await expect(page.locator('#factory')).toHaveAttribute('data-state', 'awaiting_funding');
  await expect(page.locator('#factory')).toContainText('Not live yet.');
  await expect(page.locator('#factory-dates')).toContainText('Funding needed by');
  await fake.cmd('step');
  await expect(page.locator('#factory-funding')).toContainText('1 of 3');
  await fake.cmd('step');
  await fake.cmd('step');
  await expect(page.locator('#factory')).toHaveAttribute('data-state', 'live');
  await expect(page.locator('#factory')).toContainText('The funding is buried and this app holds the whole signed tree.');
  await expect(page.locator('#factory-dates')).toContainText('Factory ends');
  await expect(page.locator('#factory-dates')).toContainText('Where this date comes from');
  await expect(page.locator('#factory')).toContainText('Nothing of yours is inside');
  await expect(page.locator('#doing')).toContainText('In a live factory.');
  await openChips(page);
  await expect(page.locator('#chips')).toContainText('Watching: this app, while it runs');

  // Home and Activity tell the same story; the saved copy of the terms never changes
  await page.goto(fake.url + '#/');
  await expect(page.locator('main')).toContainText('Tomato Garden, factory 12');
  await page.goto(fake.url + '#/activity');
  await expect(page.locator('#activity li[data-kind="factory_live"]')).toHaveCount(1);
  await page.locator('#activity li[data-kind="joined"]').getByRole('link', { name: 'The saved copy' }).click();
  await expect(page.locator('main')).toContainText('A saved copy.');
  await expect(page.locator('.sealed')).toContainText('The terms, as they were');
});

test('the signing moment: the app refuses at its own check, with both numbers, and says nothing was signed', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  await join(page);
  await fake.cmd('member-refuse');
  await fake.cmd('step');
  await fake.cmd('step');
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'left');
  const notice = page.locator('#lobby .notice.bad').first();
  await expect(notice).toContainText('Did not sign.');
  await expect(notice).toContainText('Fewest members: your limit is 20, the lobby offers 18.');
  await expect(notice).toContainText('Nothing was signed. Nothing moved.');
  await expect(page.locator('#checks li[data-check="tree_inside_conditions"]')).toHaveAttribute('data-ok', 'no');
  await expect(page.locator('#doing')).toContainText('Did not sign.');
  await expect(page.locator('#doing')).toContainText('your limit is 20, the lobby offers 18');
  // the record, with its saved copy
  await page.goto(fake.url + '#/');
  await page.locator('#todo li[data-code="refused_to_sign"]').getByRole('link', { name: 'See the record' }).click();
  await expect(page.locator('main')).toContainText('Did not sign');
  await expect(page.locator('main')).toContainText('Nothing was signed. Nothing moved.');
  await expect(page.locator('main')).toContainText('The fit check, as it was');
});

test('signing that did not finish is never called "nothing was signed"', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  await join(page);
  await fake.cmd('step');
  await fake.cmd('step');
  await fake.cmd('step');
  await fake.cmd('step');
  await fake.cmd('member-unfinished');
  await expect(page.locator('#alerts .alertbar[data-code="signing_unfinished"]')).toContainText('At risk: Signing did not finish.');
  await expect(page.locator('#lobby')).toContainText('It treats both outcomes as possible and keeps watching until this is settled. Not live.');
  await expect(page.locator('#doing')).toContainText('Signing did not finish.');
  await expect(page.locator('body')).not.toContainText(/nothing was signed/i);
  await expect(page.locator('#lobby .dates')).toContainText('At zero the start is abandoned');
  // pressing Pause now cannot call signatures back; leaving is too late
  await expect(page.locator('#leave')).toHaveCount(0);
});

// Design 2 (spec/exit.md 5.10, terms.md 9; DESIGN-2-BUILD.md F1 and F2; UX plan SC-13): before
// joining, the worst-case exit cost at the person's planning rate, T1-4's figures exactly; the
// three conditions rows; a limit one sat below the cost: Join is off, with both numbers.
test('join screen: the worst-case exit cost at the planning rate, and a limit below it refused with both numbers', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  const ec = page.locator('#exit-cost');
  await expect(ec).toContainText('What getting out could cost you in fees, before you join');
  // OD-16 (b): who pays and that it changes, said before the figures
  await expect(page.locator('#cost-who-pays')).toContainText("These fees come from your own funds, not the host's, and they change with the fee market.");
  await expect(page.locator('#cost-who-pays')).toContainText('The host keeps no reserve for them.');
  // the columns: the planning rate, then the decision's 1, 10 and 50 sat/vB; no "now" before joining
  await expect(page.locator('#cost-table thead th')).toHaveText(['If', 'At 10 sat/vB (your planning rate)', '1 sat/vB', '10 sat/vB', '50 sat/vB']);
  // T1-4's figures exactly: C_leaf 2,337 / 0 / 2,337 / 11,737; the shared levels the same; leaving alone
  // with the commitment 15,306 / 137 / 15,306 / 78,186
  await expect(page.locator('#cost-row-end td')).toHaveText(['2,337 sats', 'nothing', '2,337 sats', '11,737 sats']);
  await expect(page.locator('#cost-row-shared td')).toHaveText(['2,337 sats', 'nothing', '2,337 sats', '11,737 sats']);
  await expect(page.locator('#cost-row-leave td')).toHaveText(['15,306 sats', '137 sats', '15,306 sats', '78,186 sats']);
  await expect(page.locator('#cost-row-end th')).toContainText('Taken from your payout; no coin of yours needed.');
  await expect(page.locator('#cost-row-leave th')).toContainText('Above about 1.1 sat/vB this needs coins of yours on chain; below that only the final sweep is paid, from the swept amount itself.');
  // exit.md 5.10: leaving alone with its worst pin (rev276a M2)
  await expect(page.locator('#cost-leave')).toHaveText('Leaving alone at your planning rate costs about 15,306 sats, or up to 51,306 sats if someone deliberately delays it.');
  await expect(page.locator('#cost-end')).toHaveText('At your planning rate, collecting your money at the end date costs about 2,337 sats, or up to 11,680 sats if someone deliberately delays it.');
  await expect(page.locator('#cost-room')).toContainText('You can receive up to 500,000 sats in this channel.');
  await expect(page.locator('#cost-room')).toContainText('would lower that to 497,663 sats. You can require one in Conditions; it applies to lobbies you join after that, and the host is told.');
  await expect(page.locator('#cost-now-missing')).toHaveCount(0);
  await expect(page.locator('#cost-duty')).toHaveText('If the host does its duty (moves you, or closes your channel itself before the end date), this costs you nothing.');
  await expect(page.locator('#review')).toContainText('0.1 sat/vB on every pre-signed transaction');
  await expect(page.locator('#review')).toContainText('At the end date you are paid at least 500,000 sats.');
  // a cost is never "at most" without the rate beside it
  for (const id of ['#cost-end', '#cost-leave', '#cost-table']) await expect(page.locator(id)).not.toContainText('at most');
  await expect(page.locator('#join')).toBeEnabled();

  // the conditions: the floor, the planning rate and the limit
  await page.goto(fake.url + '#/conditions');
  await expect(page.getByLabel('Lowest pre-paid fee rate I accept')).toHaveValue('100');
  await expect(page.getByLabel('Fee rate to plan for')).toHaveValue('10000');
  await expect(page.getByLabel('Most I would pay in fees to get out, at the rate I plan for')).toHaveValue('');
  await page.getByLabel('Most I would pay in fees to get out, at the rate I plan for').fill('10625');
  await page.waitForTimeout(600);
  await page.locator('#save-conditions').click();
  await expect(page.locator('#toasts')).toContainText('Saved.');

  // one sat below the cost: the app will not join, and says why with both numbers
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await expect(page.locator('#join')).toBeDisabled();
  await expect(page.locator('#review')).toContainText('Join is off: this lobby does not fit your conditions.');
  // the compared figure (10,626, before the channel's own closing) and the card's full figure, both said (rev276a L1)
  await expect(page.locator('#refused-exit-cost')).toHaveText('At 10 sat/vB, leaving could cost 10,626 sats before your channel\'s own closing, above your limit of 10,625. Gazpacho will not join. With the closing and its sweep it is 15,306 sats, as shown above; your limit is not yet checked against that figure.');
});

test('conditions: the live fit line, tightening leaves a lobby, loosening asks for the password; several lobbies at once', async ({ page }, info) => {
  await start(info, ['--fresh-ms', '500']);
  await signIn(page, fake);
  await join(page);
  await page.goto(fake.url + '#/conditions');
  await expect(page.locator('#fitline')).toContainText('1 of 2 lobbies the app knows fit these conditions.');
  await expect(page.locator('#fitline')).toContainText('The limit that excludes most: Joining fee, at most (yours: 2,000)');
  const fee = page.getByLabel('Joining fee, at most');
  // tighten: the app would leave the lobby it is in, and says so before saving
  await fee.fill('1000');
  await expect(page.locator('#cond-warn')).toContainText('Saving this makes the app leave a lobby you joined');
  await expect(page.locator('#fitline')).toContainText('0 of 2 lobbies');
  await page.locator('#save-conditions').click();
  await expect(page.locator('#toasts')).toContainText('Saved. The app left 1 lobby that no longer fit.');
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'left');
  // loosen: the program says what loosens; saving needs the person, freshly
  await page.goto(fake.url + '#/conditions');
  await page.getByLabel('Joining fee, at most').fill('5000');
  await expect(page.locator('#cond-warn')).toContainText('This loosens: joining fee, at most.');
  await expect(page.locator('#fitline')).toContainText('2 of 2 lobbies');
  await page.waitForTimeout(600);
  await page.locator('#save-conditions').click();
  // before anything is sent, what this change loosens is shown and confirmed (13.2)
  const loosen = page.locator('dialog').filter({ has: page.locator('#loosen-confirm') });
  await expect(loosen).toContainText('This loosens: joining fee, at most.');
  await loosen.getByRole('button', { name: 'Loosen and save' }).click();
  const dlg = page.locator('dialog');
  await expect(dlg).toContainText('This loosens: joining fee, at most.');   // next to the passphrase box
  await dlg.getByLabel('Password', { exact: true }).fill(PASS);
  await dlg.getByRole('button', { name: 'Continue' }).click();
  await expect(dlg).toHaveCount(0);
  await expect(page.getByLabel('Joining fee, at most')).toHaveValue('5000');
  await expect(page.locator('#fitline')).toContainText('2 of 2 lobbies');
  // a value the program does not accept
  await page.getByLabel('Confirmations before live').fill('1');
  await page.locator('#save-conditions').click();
  await expect(page.locator('#cond-msg')).toContainText('fewer confirmations than its own floor');

  // both lobbies fit now: join both
  await page.goto(fake.url + '#/lobby/lob_b19d');
  await joinClick(page);
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'ready');
  await join(page);
  await page.goto(fake.url + '#/');
  await expect(page.locator('main')).toContainText('Tomato Garden, daily factory');
  await expect(page.locator('main')).toContainText('Basil Corner');
  await expect(page.locator('main .pill', { hasText: 'Ready' })).toHaveCount(2);

  // Pause leaves the lobbies that had not started, and says so
  await page.locator('#pause').click();
  await expect(page.locator('#toasts')).toContainText('Paused. Gazpacho left');
  await expect(page.locator('#doing')).toContainText('Paused.');
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await joinClick(page);
  await expect(page.locator('#review [data-code="paused"]')).toBeVisible();
});

// The opt-in host reserve (spec/terms.md 4.2a, OD-16 (b); local-api.md 13.2, 14.1): off by default; turned on in
// Conditions it is a tightening (no password), and the lobby then says the amount, the smaller receiving room and
// that the host is told; the seat keeps its join's reserve when the setting is turned off afterwards, which is a
// loosening the person confirms by name.
test('the host reserve: required in Conditions, said with its cost before joining, kept by the seat when turned off', async ({ page }, info) => {
  await start(info, ['--fresh-ms', '500']);      // the join's password is no longer fresh when the loosening is saved
  await signIn(page, fake);
  const puts = [];
  page.on('request', (r) => { if (r.method() === 'PUT' && r.url().endsWith('/api/v1/conditions')) puts.push(JSON.parse(r.postData())); });
  await page.goto(fake.url + '#/conditions');
  const box = page.getByLabel('Require a host reserve');
  await expect(box).not.toBeChecked();                                     // off by default
  await expect(page.locator('#cond-reserve-note')).toContainText('You can receive that much less.');
  await expect(page.locator('#cond-reserve-note')).toContainText('The amount is fixed when you join a lobby; a change here applies to lobbies you join later.');
  await expect(page.locator('#cond-reserve-note')).toContainText('The host is told that you require it, and could decline such members in other lobbies.');
  await box.check();
  await page.waitForTimeout(600);
  await expect(page.locator('#cond-warn')).not.toContainText('This loosens');    // requiring it widens nothing
  await page.locator('#save-conditions').click();
  await expect(page.locator('#toasts')).toContainText('Saved.');
  await expect(page.locator('dialog')).toHaveCount(0);                     // no confirmation, no password
  expect(puts).toHaveLength(1);
  expect(puts[0].conditions.require_host_reserve).toBe(true);
  expect(puts[0].confirm_loosens).toEqual([]);
  await expect(page.getByLabel('Require a host reserve')).toBeChecked();   // read back from the program

  // before joining: the amount, the room with it beside the room without, and that the host is told
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await expect(page.locator('#cost-who-pays')).toContainText("These fees come from your own funds, not the host's, and they change with the fee market.");
  await expect(page.locator('#cost-who-pays')).toContainText('The host keeps 2,337 sats in reserve in your channel, because you require it.');
  await expect(page.locator('#cost-who-pays')).not.toContainText('no reserve');
  await expect(page.locator('#cost-room')).toHaveAttribute('data-reserve-sat', '2337');
  await expect(page.locator('#cost-room')).toHaveText('You can receive up to 497,663 sats in this channel, instead of 500,000 sats, because of the host reserve you require. It is fixed when you join, and the host is told that you require it.');
  await expect(page.locator('#join')).toBeEnabled();
  await joinClick(page);
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'ready');

  // turning it off loosens: named on the screen, confirmed by name, then the password
  await page.goto(fake.url + '#/conditions');
  await page.getByLabel('Require a host reserve').uncheck();
  await expect(page.locator('#cond-warn')).toContainText('This loosens: require a host reserve.');
  await expect(page.locator('#cond-warn')).toContainText('It applies to lobbies you join from now on, not to ones you are in.');
  await page.waitForTimeout(600);
  await page.locator('#save-conditions').click();
  const loosen = page.locator('dialog').filter({ has: page.locator('#loosen-confirm') });
  await expect(loosen).toContainText('Loosen these conditions?');
  await expect(loosen).toContainText('This loosens: require a host reserve.');
  expect(puts).toHaveLength(1);                                            // nothing sent before the person says yes
  await loosen.getByRole('button', { name: 'Loosen and save' }).click();
  const dlg = page.locator('dialog');
  await expect(dlg).toContainText('This loosens: require a host reserve.');      // next to the password box
  await dlg.getByLabel('Password', { exact: true }).fill(PASS);
  await dlg.getByRole('button', { name: 'Continue' }).click();
  await expect(dlg).toHaveCount(0);
  await expect(page.locator('#toasts')).toContainText('Saved.');
  await expect(page.getByLabel('Require a host reserve')).not.toBeChecked();
  expect(puts.length).toBeGreaterThanOrEqual(2);
  expect(puts[puts.length - 1].conditions.require_host_reserve).toBe(false);
  expect(puts[puts.length - 1].confirm_loosens).toEqual(['require_host_reserve']);

  // a lobby not joined follows the setting: none
  await page.goto(fake.url + '#/lobby/lob_b19d');
  await expect(page.locator('#cost-who-pays')).toContainText('The host keeps no reserve for them.');
  await expect(page.locator('#cost-room')).not.toHaveAttribute('data-reserve-sat');
  await expect(page.locator('#cost-room')).toContainText('You can receive up to 500,000 sats in this channel.');

  // the seat taken with it keeps it (the join's value, whatever the setting is now); the app did not leave, and the
  // live factory's own figures still carry the reserve
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'ready');
  for (let i = 0; i < 5; i++) await fake.cmd('step');
  await expect(page.locator('#lobby')).toHaveAttribute('data-stage', 'funding');
  await page.locator('#funding').getByRole('link', { name: 'Open the factory' }).click();
  for (let i = 0; i < 3; i++) await fake.cmd('step');
  await expect(page.locator('#factory')).toHaveAttribute('data-state', 'live');
  const live = page.locator('#factory-exit-cost');
  await expect(live.locator('#cost-who-pays')).toContainText('The host keeps 2,337 sats in reserve in your channel, because you require it.');
  await expect(live.locator('#cost-room')).toHaveAttribute('data-reserve-sat', '2337');
  await expect(live.locator('#cost-room')).toContainText('You can receive up to 497,663 sats in this channel, instead of 500,000 sats, because of the host reserve you require.');
});

// rev450d L2: turned on after the join. The seat has none (its join's value stands), and the screens say why and what
// would declare one, never to turn on a setting that is on; the live factory says it without the way back.
test('the host reserve: turned on after joining, the seat is said to have none, and why', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await joinClick(page);
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'ready');
  await expect(page.locator('#reserve-after-join')).toHaveCount(0);   // not required: nothing to say
  await page.goto(fake.url + '#/conditions');
  await page.getByLabel('Require a host reserve').check();
  await page.waitForTimeout(600);
  await page.locator('#save-conditions').click();
  await expect(page.locator('#toasts')).toContainText('Saved.');

  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'ready');
  await expect(page.locator('#reserve-after-join')).toContainText('No host reserve in this lobby.');
  await expect(page.locator('#reserve-after-join')).toContainText('You can receive up to 500,000 sats in this channel. You joined here before you required a host reserve, so there is none in this channel; the setting applies to lobbies you join after turning it on. If you leave this lobby before its factory is signed and join it again, the host is told that you require one, and you can receive up to 497,663 sats.');
  // a lobby not joined follows the setting
  await page.goto(fake.url + '#/lobby/lob_b19d');
  await expect(page.locator('#cost-room')).toHaveAttribute('data-reserve-sat', '2337');
  await expect(page.locator('#reserve-after-join')).toHaveCount(0);

  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'ready');
  for (let i = 0; i < 5; i++) await fake.cmd('step');
  await expect(page.locator('#lobby')).toHaveAttribute('data-stage', 'funding');
  await expect(page.locator('#reserve-after-join')).toContainText('so there is none in this channel');
  await expect(page.locator('#reserve-after-join')).not.toContainText('If you leave this lobby');   // too late for it
  await page.locator('#funding').getByRole('link', { name: 'Open the factory' }).click();
  for (let i = 0; i < 3; i++) await fake.cmd('step');
  await expect(page.locator('#factory')).toHaveAttribute('data-state', 'live');
  await expect(page.locator('#factory-exit-cost #cost-room')).toHaveText('You can receive up to 500,000 sats in this channel. You joined here before you required a host reserve, so there is none in this channel; the setting applies to lobbies you join after turning it on.');
});

// terms.md 4.2a, 9: a lobby where the required reserve cannot be kept does not fit. Join is off, and the reason is
// in the person's words: with both numbers when it would pass half of the channel, without when the lobby's
// factories carry none. The fake's line "reserve-refuse N" sets the most the lobbies hold.
test('the host reserve: a lobby that cannot keep it is refused in plain words, with both numbers', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  await fake.cmd('reserve-refuse 1000');
  // with the setting off the lobby fits whatever it could hold
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await expect(page.locator('#join')).toBeEnabled();
  await expect(page.locator('#refused-host-reserve')).toHaveCount(0);
  await page.goto(fake.url + '#/conditions');
  await expect(page.locator('#fitline')).toContainText('1 of 2 lobbies');
  await page.getByLabel('Require a host reserve').check();
  await expect(page.locator('#fitline')).toContainText('0 of 2 lobbies');   // said before saving
  await page.waitForTimeout(600);
  await page.locator('#save-conditions').click();
  await expect(page.locator('#toasts')).toContainText('Saved.');

  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await expect(page.locator('#join')).toBeDisabled();
  await expect(page.locator('#review')).toContainText('Join is off: this lobby does not fit your conditions.');
  await expect(page.locator('#refused-host-reserve')).toHaveText('The host reserve you require would take more than half your receiving room at your planning rate: it would be 2,337 sats, and this lobby allows at most 1,000. Gazpacho will not join.');

  // factories that carry no reserve at all: no numbers, the same refusal
  await fake.cmd('reserve-refuse 0');
  await page.goto(fake.url + '#/lobbies');
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await expect(page.locator('#refused-host-reserve')).toHaveText("The host reserve you require cannot be kept in this lobby's factories. Gazpacho will not join.");
  await expect(page.locator('#join')).toBeDisabled();
  await expect(page.locator('body')).not.toContainText('undefined');
});

// D-hostres-3: where collecting the payout costs nothing extra at the planning rate, the required reserve is 0.
// The screens say so plainly: the host keeps nothing extra and the room is whole; never "keeps 0 sats" or
// "instead of".
test('the host reserve: at a reserve of 0 the screens say the host keeps nothing extra and the room is whole', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  await fake.cmd('reserve-zero');
  await page.goto(fake.url + '#/conditions');
  await expect(page.locator('#cond-reserve-note')).toContainText('The host then always keeps an amount in your channel: what collecting your money at the end date would cost in fees at the rate you plan for (nothing at about 1 sat/vB, where it costs nothing extra).');
  await expect(page.locator('#cond-reserve-note')).not.toContainText('a little');
  await page.getByLabel('Require a host reserve').check();
  await page.waitForTimeout(600);
  await page.locator('#save-conditions').click();
  await expect(page.locator('#toasts')).toContainText('Saved.');
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await expect(page.locator('#cost-who-pays')).toContainText('You require a host reserve, but at the rate you planned for it is nothing: the host keeps nothing extra.');
  await expect(page.locator('#cost-room')).toHaveAttribute('data-reserve-sat', '0');
  await expect(page.locator('#cost-room')).toHaveText('You can receive up to 500,000 sats in this channel. The host reserve you require is nothing at the rate you planned for, so it lowers nothing. It is fixed when you join, and the host is told that you require it.');
  for (const id of ['#cost-who-pays', '#cost-room']) {
    await expect(page.locator(id)).not.toContainText(/(^|[^\d,])0 sats/);       // never "keeps 0 sats"
    await expect(page.locator(id)).not.toContainText('instead of');
    await expect(page.locator(id)).not.toContainText('no reserve');
  }
  await expect(page.locator('#join')).toBeEnabled();
});

test('conditions: a loosening whose list changed at saving is shown again, and only the shown list is sent', async ({ page }, info) => {
  // the fake's second preview on loosens max_fee_ppm too (gz-api-fake --loosen-extra-after 2):
  // the save-time preview then differs from the one on screen (local-api.md 13.2)
  await start(info, ['--loosen-extra-after', '2']);
  await signIn(page, fake);
  await page.goto(fake.url + '#/conditions');
  const puts = [];
  page.on('request', (r) => { if (r.method() === 'PUT' && r.url().endsWith('/api/v1/conditions')) puts.push(JSON.parse(r.postData())); });
  await page.getByLabel('Joining fee, at most').fill('5000');
  await expect(page.locator('#cond-warn')).toContainText('This loosens: joining fee, at most.');    // on screen
  await page.locator('#save-conditions').click();
  const loosen = page.locator('dialog').filter({ has: page.locator('#loosen-confirm') });
  await expect(loosen).toContainText('What this saves loosens has changed');
  await expect(loosen).toContainText('This loosens: joining fee, at most, payment fee, share, at most.');
  expect(puts).toHaveLength(0);                                                                 // nothing sent before the person says yes
  await loosen.getByRole('button', { name: 'Loosen and save' }).click();
  await expect(page.locator('#toasts')).toContainText('Saved');
  expect(puts).toHaveLength(1);
  expect(puts[0].confirm_loosens).toEqual(['max_joining_fee_sat', 'max_fee_ppm']);                 // exactly the list shown
});

test('host a lobby: terms with a live preview, open with the password, seats, a member seen to refuse, start, funding by itself, live', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  await page.goto(fake.url + '#/host');
  await expect(page.locator('main')).toContainText('Every wallet can host.');
  await page.locator('#write-terms').click();
  // the preview is the program's: problems, funding, what members will see
  await expect(page.locator('#preview [data-problem="name_missing"]')).toBeVisible();
  await expect(page.locator('#open-lobby')).toBeDisabled();
  await page.getByLabel('Lobby name').fill('Lemon Yard, first lobby');
  await page.getByLabel(/^Target/).fill('2');
  await expect(page.locator('#preview [data-problem="target_below_minimum"]')).toBeVisible();
  await page.getByLabel(/^Target/).fill('4');
  await expect(page.locator('#preview')).toContainText('These terms can be opened.');
  await expect(page.locator('#preview')).toContainText('3,000,000 sats');
  await expect(page.locator('#preview .sealed')).toContainText('preview, not signed yet');
  await page.waitForTimeout(1100); // one passphrase attempt a second (4.3)
  await page.locator('#open-lobby').click();
  const dlg = page.locator('dialog');
  await expect(dlg).toContainText('Opening sets aside 3,000,000 sats');
  await expect(dlg).toContainText('publishes the funding by itself');
  await dlg.getByLabel('Password', { exact: true }).fill('not the passphrase at all');
  await dlg.getByRole('button', { name: 'Sign and open' }).click();
  await expect(dlg.locator('[data-code="wrong_passphrase"]')).toBeVisible();
  await page.waitForTimeout(1100);
  await dlg.getByLabel('Password', { exact: true }).fill(PASS);
  await dlg.getByRole('button', { name: 'Sign and open' }).click();

  await expect(page.locator('#host-lobby')).toHaveAttribute('data-stage', 'open');
  await expect(page.getByRole('heading', { level: 1 })).toHaveText('Lemon Yard, first lobby');
  await expect(page.locator('#host-counts')).toContainText('0 ready of 4');
  await expect(page.locator('#start')).toBeDisabled();
  await expect(page.locator('#start-off')).toContainText('fewer than the minimum are ready');
  await openChips(page);
  await expect(page.locator('#chips')).toContainText('Hosting: 1 lobby open, 0 factories');

  // locking is refused while a hosted lobby is open
  await page.goto(fake.url + '#/settings');
  await page.locator('#lock').click();
  await page.locator('dialog').getByRole('button', { name: 'Lock', exact: true }).click();
  await expect(page.locator('#lock-msg [data-code="hosting_lobby_open"]')).toBeVisible();

  // members arrive; one is removed before the start
  await page.goto(fake.url + '#/host/lobby/lob_4c08');
  await fake.cmd('host-seats 3');
  await expect(page.locator('#host-counts')).toContainText('3 ready of 4');
  await expect(page.locator('#seats tbody tr')).toHaveCount(3);
  await page.locator('#seats button[data-remove]').last().click();
  await page.locator('dialog').getByRole('button', { name: 'Remove', exact: true }).click();
  await expect(page.locator('#host-counts')).toContainText('2 ready of 4');
  await fake.cmd('host-seats 3');
  await expect(page.locator('#start')).toBeEnabled();
  await page.goto(fake.url + '#/');
  await expect(page.locator('#todo li[data-code="host_can_start"]')).toBeVisible();
  await page.locator('#todo li[data-code="host_can_start"]').getByRole('link').click();

  // an early start; a member whose own check fails is seen to leave, and the lobby is Open again
  await page.locator('#start').click();
  await expect(page.locator('#host-lobby')).toHaveAttribute('data-stage', 'ready_check');
  await expect(page.locator('#cancel')).toHaveCount(0);
  await fake.cmd('host-leave');
  await expect(page.locator('#host-lobby')).toHaveAttribute('data-stage', 'open');
  await expect(page.locator('#seats tr[data-seat-state="left"]')).toHaveCount(1);
  await expect(page.locator('main')).toContainText('A member left at its own check.');
  await expect(page.locator('main')).toContainText('Nothing was signed with it');

  // the target is reached: the start, the signing and the funding follow by themselves
  await fake.cmd('host-seats 4');
  await expect(page.locator('#host-lobby')).toHaveAttribute('data-stage', 'ready_check');
  await fake.cmd('step');
  await expect(page.locator('#host-round')).toContainText('Collecting the first round.');
  await fake.cmd('step');
  await fake.cmd('step');
  await expect(page.locator('#host-round')).toContainText('Every signature is in.');
  await fake.cmd('step');
  await expect(page.locator('#host-lobby')).toHaveAttribute('data-stage', 'funding');
  await expect(page.locator('#host-funding')).toContainText('Published by the app itself.');
  await page.locator('#host-funding').getByRole('link', { name: 'Open the factory' }).click();
  await expect(page.locator('#factory')).toHaveAttribute('data-state', 'awaiting_funding');
  await expect(page.locator('#factory')).toContainText('You host');
  await fake.cmd('step');
  await fake.cmd('step');
  await fake.cmd('step');
  await expect(page.locator('#factory')).toHaveAttribute('data-state', 'live');
  await page.goto(fake.url + '#/');
  await expect(page.locator('main')).toContainText(/In factories you host\s*3,000,000/);
});

test('a hosted lobby can be cancelled before signing; the coins set aside are free again', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  await page.goto(fake.url + '#/host/new');
  await page.getByLabel('Lobby name').fill('Short-lived');
  await expect(page.locator('#open-lobby')).toBeEnabled();
  await page.waitForTimeout(1100);
  await page.locator('#open-lobby').click();
  await page.locator('dialog').getByLabel('Password', { exact: true }).fill(PASS);
  await page.locator('dialog').getByRole('button', { name: 'Sign and open' }).click();
  await expect(page.locator('#host-funding')).toContainText('3,000,000 sats');
  await page.locator('#cancel').click();
  await page.locator('dialog').getByRole('button', { name: 'Cancel the lobby' }).click();
  await expect(page.locator('#host-lobby')).toHaveAttribute('data-stage', 'cancelled');
  await page.goto(fake.url + '#/');
  await expect(page.locator('#money-free')).toContainText('42,000,000');
});

test('node busy: the page says so, and the retry is the same request, done once', async ({ page }, info) => {
  await start(info, ['--held-ms', '1500']);
  await signIn(page, fake);
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await fake.cmd('hold forever'); // the save is never confirmed: the server answers 503 node_busy
  await joinClick(page);
  await expect(page.locator('#review [data-code="node_busy"]')).toContainText('still saving your last request');
  const first = page.gzRequests.length;
  await fake.cmd('release');
  await page.locator('#join').click(); // the same request id, no passphrase: a replay may omit it (7.4)
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'ready');
  expect(page.gzRequests.length).toBeGreaterThan(first);
});

test('the chain view in doubt: at risk on every screen, figures marked old, joining refused', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  await fake.cmd('chain disagree');
  await expect(page.locator('#alerts .alertbar[data-code="chain_disagree"]')).toContainText('The chain servers disagree.');
  await expect(page.locator('#doing')).toContainText('At risk: the chain view is in doubt.');
  await expect(page.locator('main')).toContainText('These figures may be old.');
  await expect(page.locator('body')).not.toContainText(/has not moved/i);
  await openChips(page);
  await expect(page.locator('#chips')).toContainText('Chain: servers disagree');
  await expect(page.locator('#chips')).toContainText('Watching: nothing to watch');
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await expect(page.locator('#alerts .alertbar[data-code="chain_disagree"]')).toBeVisible();
  await joinClick(page);
  await expect(page.locator('#review [data-code="chain_in_doubt"]')).toBeVisible();
  await fake.cmd('chain one_source');
  await expect(page.locator('#alerts .alertbar[data-code="chain_one_source"]')).toContainText('Only one chain server answers.');
  await fake.cmd('chain agree');
  await expect(page.locator('#alerts .alertbar')).toHaveCount(0);
});

test('the event stream drops and resumes: the page says it is behind, then catches up', async ({ page }, info) => {
  const tunnel = await startTunnel();
  try {
    await start(info, ['--tunnel-port', String(tunnel.port)]);
    tunnel.setTarget(fake.port);
    const base = `http://127.0.0.1:${tunnel.port}`;
    allow(info, fake, base);
    await signIn(page, fake, PASS, base + '/');
    await openChips(page);
    await expect(page.locator('#live-chip')).toHaveAttribute('data-state', 'open');
    // the tunnel fails: every connection is cut, and something changes meanwhile
    tunnel.pause(true);
    tunnel.drop();
    await expect(page.locator('#live-chip')).toHaveAttribute('data-state', 'reconnecting');
    await expect(page.locator('#live-chip')).toContainText('what you see may be old');
    await fake.cmd('chain disagree');
    await expect(page.locator('#alerts .alertbar[data-code="chain_disagree"]')).toHaveCount(0);
    tunnel.pause(false);
    // it comes back by itself, and the missed change arrives
    await expect(page.locator('#live-chip')).toHaveAttribute('data-state', 'open', { timeout: 20000 });
    await expect(page.locator('#alerts .alertbar[data-code="chain_disagree"]')).toBeVisible();
    // and it still follows live
    await fake.cmd('chain agree');
    await expect(page.locator('#alerts .alertbar')).toHaveCount(0);
  } finally {
    tunnel.stop();
  }
});

test('the program stops answering: plain words, and a way to try again', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  fake.proc.kill('SIGKILL');
  await page.goto(fake.url + '#/lobbies');
  await expect(page.locator('main')).toContainText('Gazpacho is not answering.');
  await expect(page.getByRole('button', { name: 'Try again' })).toBeVisible();
});

// ---- review of PR 45: each of these failed before its fix -----------------------------

const LIST_WANT = 'Lobby types I accept: your limit is safety, standard, the lobby offers starter. ' +
  'Payment sizes: your limit is 100 to 200,000, the lobby offers 1,000 to 500,000.';

test('M1: a refusal on a list and a range shows both values: at join, at the check, in the strip and the record', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  await fake.cmd('join-refuse-list');
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await joinClick(page);
  await expect(page.locator('#join-msg [data-code="conditions_not_met"]')).toContainText(LIST_WANT);
  await joinClick(page);
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'ready');
  await fake.cmd('member-refuse-list');
  await fake.cmd('step');
  await fake.cmd('step');
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'left');
  await expect(page.locator('#lobby .notice.bad').first()).toContainText(LIST_WANT);
  await expect(page.locator('#doing')).toContainText(LIST_WANT);
  await page.goto(fake.url + '#/activity');
  await expect(page.locator('#activity li[data-kind="refused"]').first()).toContainText(LIST_WANT);
  await page.goto(fake.url + '#/activity/act_2001');
  await expect(page.locator('main')).toContainText(LIST_WANT);
});

test('L5: a refusal at a fixed safety check says which check', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  await join(page);
  await fake.cmd('member-refuse-safety');
  await fake.cmd('step');
  await fake.cmd('step');
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'left');
  await expect(page.locator('#lobby .notice.bad').first()).toContainText('A fixed safety check failed.');
  await expect(page.locator('#lobby .notice.bad').first()).toContainText('Nothing was signed. Nothing moved.');
  await expect(page.locator('#checks li[data-check="safety_checks"]')).toHaveAttribute('data-ok', 'no');
});

test('L4b: a request kept after node busy is never sent again with a different body', async ({ page }, info) => {
  await start(info, ['--held-ms', '1500']);
  await signIn(page, fake);
  await join(page);
  await fake.cmd('hold forever');
  await page.locator('#ready-toggle').click(); // "I am not ready"
  await expect(page.locator('#seat-msg [data-code="node_busy"]')).toBeVisible();
  await fake.cmd('release');
  await fake.cmd('hold off');
  await fake.cmd('chain lagging'); // an event: the screen is drawn again, now "not ready"
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'joined_not_ready');
  await readyAgain(page); // "I am ready": a request of its own
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'ready');
  await expect(page.locator('[data-code="request_id_reused"]')).toHaveCount(0);
});

test('L6: a held call waits for its save under the default limits (held_ms is 30 s, not 0)', async ({ page }, info) => {
  await start(info); // no --held-ms: the server's own default
  await signIn(page, fake);
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await fake.cmd('hold on');
  await joinClick(page);
  await page.waitForTimeout(4000);
  await expect(page.locator('#join-msg [data-code]')).toHaveCount(0);
  await expect(page.locator('#join')).toBeDisabled();
  await fake.cmd('hold off');
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'ready');
});

test('L2b: a new receiving address stays on screen when the screen is drawn again', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  await page.goto(fake.url + '#/settings');
  await page.getByRole('button', { name: 'Show a new address' }).click();
  const addr = await page.locator('#address pre').innerText();
  expect(addr).toMatch(/^tb1p/);
  await page.locator('#onchain').evaluate((e) => e.setAttribute('data-old', '1'));
  await fake.cmd('chain lagging');
  await expect(page.locator('#onchain[data-old]')).toHaveCount(0); // drawn again
  await expect(page.locator('#address pre')).toHaveText(addr);
});

test('L2: the 24 words shown from Settings stay through a dropped and resumed stream', async ({ page }, info) => {
  const tunnel = await startTunnel();
  try {
    await start(info, ['--tunnel-port', String(tunnel.port)]);
    tunnel.setTarget(fake.port);
    const base = `http://127.0.0.1:${tunnel.port}`;
    allow(info, fake, base);
    await signIn(page, fake, PASS, base + '/');
    await page.goto(base + '/#/settings/words');
    await page.getByRole('button', { name: 'Show the 24 words' }).click();
    await page.waitForTimeout(1100); // one passphrase attempt a second (4.3)
    await page.locator('dialog').getByLabel('Password', { exact: true }).fill(PASS);
    await page.locator('dialog').getByRole('button', { name: 'Show the words' }).click();
    await page.getByRole('button', { name: 'Show the words' }).click();
    await expect(page.locator('ol.words li')).toHaveCount(24);
    tunnel.pause(true);
    tunnel.drop();
    await expect(page.locator('#live-chip')).toHaveAttribute('data-state', 'reconnecting');
    tunnel.pause(false);
    await expect(page.locator('#live-chip')).toHaveAttribute('data-state', 'open', { timeout: 20000 });
    await page.waitForTimeout(800); // the reset that follows a reconnect
    await expect(page.locator('ol.words li')).toHaveCount(24);
  } finally {
    tunnel.stop();
  }
});

test('M17: the retry after node busy carries the same request id, and acts once', async ({ page }, info) => {
  await start(info, ['--held-ms', '1500']);
  await signIn(page, fake);
  const ids = [];
  page.on('request', (r) => { if (r.url().endsWith('/join')) ids.push(JSON.parse(r.postData()).request_id); });
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await fake.cmd('hold forever');
  await joinClick(page);
  await expect(page.locator('#join-msg [data-code="node_busy"]')).toBeVisible();
  await fake.cmd('release');
  await fake.cmd('hold off');
  await page.locator('#join').click(); // the same request id, no passphrase: a replay may omit it (7.4)
  await expect(page.locator('#lobby')).toHaveAttribute('data-seat', 'ready');
  expect(ids).toHaveLength(2);
  expect(ids[1]).toBe(ids[0]);
});

// ---- the join rule (terms.md 9; local-api.md 13.4): the host pre-pays less than this app joins at -----------

test('a host that pre-pays too little: Join is off, both rates in plain words, and no way round it', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  let least = 100, posts = 0;
  const low = () => ({ class: 'does_not_fit', compared_with: 'whole_range', counted_from: 30, conditions_version: 1,
    rows: [{ term: 'min_host_rate_sat_per_kvb', offered: 50, yours: least, result: 'fails' }] });
  await page.route(/\/api\/v1\/lobbies\/lob_7k2q$/, async (r) => {
    const res = await r.fetch();
    const j = await res.json();
    if (least) j.fit = low();
    await r.fulfill({ response: res, json: j });
  });
  await page.route(/\/api\/v1\/lobbies\/lob_7k2q\/join$/, async (r) => {
    posts++;
    await r.fulfill({ status: 409, json: { code: 'host_rate_too_low', message: 'x', field: null,
      params: { minimum_sat_per_kvb: 100, offered_sat_per_kvb: 50 } } });
  });
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  const box = page.locator('#refused-host-rate');
  await expect(box).toContainText('Join is off: the host pre-pays too little for exits.');
  await expect(box).toContainText('This host pre-pays 0.05 sat/vB');
  await expect(box).toContainText('at least 0.1 sat/vB');
  await expect(box).toContainText('This is not one of your settings.');
  await expect(page.locator('#join')).toBeDisabled();
  await expect(page.locator('#review')).not.toContainText('does not fit your conditions');
  await expect(page.locator('#review').getByRole('link', { name: 'See my conditions' })).toHaveCount(0);
  // an answer that comes only at the join (the row was read before the program knew) says the same
  least = 0;
  await page.goto(fake.url + '#/lobbies');
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await joinClick(page);
  await expect(page.locator('#join-msg [data-code="host_rate_too_low"]')).toContainText('This host pre-pays 0.05 sat/vB');
  await expect(page.locator('#join-msg')).toContainText('at least 0.1 sat/vB');
  await expect(page.locator('#join-msg')).toContainText('Nothing was joined.');
  expect(posts).toBe(1);
});

test('a claim delay outside the bounds: Join is off, both numbers in plain words, and no way round it', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  let row = { term: 'claim_delay_blocks', offered: 36, yours: 144, result: 'fails' }, posts = 0, shown = 36;
  await page.route(/\/api\/v1\/lobbies\/lob_7k2q$/, async (r) => {
    const res = await r.fetch();
    const j = await res.json();
    j.terms.outer.claim_delay_blocks = shown;
    if (row) j.fit = { class: 'does_not_fit', compared_with: 'whole_range', counted_from: 30, conditions_version: 1, rows: [row] };
    await r.fulfill({ response: res, json: j });
  });
  await page.route(/\/api\/v1\/lobbies\/lob_7k2q\/join$/, async (r) => {
    posts++;
    await r.fulfill({ status: 409, json: { code: 'claim_delay_out_of_bounds', message: 'x', field: null,
      params: { bound_blocks: 1008, offered_blocks: 1009 } } });
  });
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  const box = page.locator('#refused-claim-delay');
  await expect(box).toContainText('gives you 36 blocks to claim a payment');
  await expect(box).toContainText('at least 144 blocks');
  await expect(box).toContainText('This is not one of your settings.');
  // the term is among the lobby's terms in plain words, with its time, whether or not it is refused (rev447b L2)
  const fact = page.locator('dl.facts div', { hasText: 'Time to claim a payment on the chain' });
  await expect(fact).toHaveCount(1);
  await expect(fact).toContainText('36 blocks');
  await expect(fact).toContainText('hours');
  await expect(page.locator('body')).not.toContainText(/claim delay/i);
  // terms that have no such term: no row, and the refusal never says "0 blocks" (rev447b L1)
  shown = null;
  row = { term: 'claim_delay_blocks', offered: 0, yours: 144, result: 'fails' };
  await page.goto(fake.url + '#/lobbies');
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await expect(box).toContainText('do not say how long you have to claim a payment');
  await expect(box).toContainText('at least 144 blocks');
  await expect(box).not.toContainText('0 blocks');
  await expect(fact).toHaveCount(0);
  await expect(page.locator('#join')).toBeDisabled();
  shown = 144;
  await expect(page.locator('#join')).toBeDisabled();
  await expect(page.locator('#review')).not.toContainText('does not fit your conditions');
  await expect(page.locator('#review').getByRole('link', { name: 'See my conditions' })).toHaveCount(0);
  row = null;   // an answer that comes only at the join says the same
  await page.goto(fake.url + '#/lobbies');
  await page.goto(fake.url + '#/lobby/lob_7k2q');
  await joinClick(page);
  await expect(page.locator('#join-msg [data-code="claim_delay_out_of_bounds"]')).toContainText('at most 1,008 blocks');
  await expect(page.locator('#join-msg')).toContainText('Nothing was joined.');
  expect(posts).toBe(1);
  const said = await page.evaluate(() => [
    window.gz.words.claimDelayText(144, 0),
    window.gz.words.failuresText([{ condition: 'claim_delay_blocks', yours: 144, offered: 1 }]),
    window.gz.words.hostWarningText({ code: 'claim_delay_out_of_bounds', bound_blocks: 144, offered_blocks: 143 })]);
  expect(said[0]).toContain('no safe number for this network yet');
  expect(said[1]).toContain('gives you 1 block to claim');
  expect(said[1]).not.toContain('your limit is');
  expect(said[2]).toContain('at least 144 blocks');
  const none = await page.evaluate(() => [
    window.gz.words.claimDelayText(0, 144),
    window.gz.words.failuresText([{ condition: 'claim_delay_blocks', yours: 144, offered: 0 }]),
    window.gz.words.errorText({ code: 'claim_delay_out_of_bounds' })]);
  expect(none[0]).toContain('do not say how long you have to claim a payment');
  expect(none[0]).toContain('at least 144 blocks');
  expect(none[0]).not.toContain('0 blocks');
  expect(none[1]).toContain('do not say how long');
  expect(none[2]).toContain('time this host gives you to claim a payment on the chain');   // no bare term (rev447b N3)
  expect(none[2]).not.toMatch(/claim delay/i);
});

test('the join rule is never called a limit of the person\'s own, and a host under it is warned', async ({ page }, info) => {
  await start(info);
  await signIn(page, fake);
  const said = await page.evaluate(() => window.gz.words.failuresText([
    { condition: 'min_host_rate_sat_per_kvb', yours: 100, offered: 99 }, { condition: 'min_members', yours: 5, offered: 3 }]));
  expect(said).toContain('This host pre-pays 0.099 sat/vB');
  expect(said).toContain('at least 0.1 sat/vB. This is not one of your settings.');
  expect(said).not.toContain('your limit is 100');
  expect(said).toContain('Fewest members: your limit is 5, the lobby offers 3.');
  let warnings = [{ field: '/tree_feerate_sat_per_kvb', code: 'host_rate_too_low', minimum_sat_per_kvb: 100, offered_sat_per_kvb: 99 }];
  await page.route(/\/api\/v1\/host\/preview$/, async (r) => {
    const res = await r.fetch();
    const j = await res.json();
    j.warnings = warnings;
    await r.fulfill({ response: res, json: j });
  });
  await page.goto(fake.url + '#/host/new');
  await page.getByLabel('Lobby name').fill('Low');
  await expect(page.locator('#host-warnings')).toContainText('Nobody could join this lobby.');
  await expect(page.locator('#host-warnings')).toContainText('These terms pre-pay 0.099 sat/vB');
  await expect(page.locator('#host-warnings')).toContainText('only at 0.1 sat/vB or more');
  // the claim delay's warning on the host's own preview (rev447b N5)
  warnings = [{ field: '/claim_delay_blocks', code: 'claim_delay_out_of_bounds', bound_blocks: 144, offered_blocks: 143 }];
  await page.getByLabel('Lobby name').fill('Short');
  await expect(page.locator('#host-warnings')).toContainText('Nobody could join this lobby.');
  await expect(page.locator('#host-warnings')).toContainText('These terms give members 143 blocks to claim a payment on the chain.');
  await expect(page.locator('#host-warnings')).toContainText('only if it is at least 144 blocks');
  await expect(page.locator('#host-warnings')).not.toContainText('pre-pay');
  warnings = [];
  await page.getByLabel('Lobby name').fill('Fair');
  await expect(page.locator('#host-warnings')).toHaveCount(0);
});
