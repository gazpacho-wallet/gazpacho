// SPDX-License-Identifier: MIT
// Slice 1.5: the factories view (UX plan SC-2, SC-10, SC-11; audit G3) and
// dates first (section 3, UX-D4, UX-D13), against the fake backend's
// Slice 1.5 scene ("s15"). TEST ONLY.
import { test, expect, startFake, allow, signIn, FAKE } from './helpers.mjs';

test.skip(!FAKE, 'GZ_API_FAKE is not set');
// Dates are shown in local time: the tests pin the zone and the page's clock
// (the fake's clock, 2026-11-11 22:00 UTC at its tip, block 330,437).
test.use({ timezoneId: 'UTC' });

let fake;
test.afterEach(() => fake && fake.stop());
export async function start15(page, info, lines = []) {
  fake = await startFake({ locked: true });
  allow(info, fake);
  await page.clock.setFixedTime(new Date('2026-11-11T22:00:00Z'));
  await fake.cmd('s15');
  for (const l of lines) await fake.cmd(l);
  await signIn(page, fake);
  return fake;
}

// The review of #400 (HH-23): the screen asks for the watched factories on their own, every page, so a live
// factory is listed however many past ones are newer; and a list the program could not hold whole says so.
// The program's two listings are stood in for here from the fake's rows: `?show=watched` gives only the
// watched ones (marked incomplete), the plain list only past ones, with more to come.
test('a live factory is listed from the watched list; an incomplete list and older past ones are said', async ({ page }, info) => {
  await start15(page, info);
  const ACTIVE = ['awaiting_funding', 'live', 'exiting', 'funding_reorganised'];
  const asked = [];
  await page.route(/\/api\/v1\/factories(\?.*)?$/, async (r) => {
    const url = new URL(r.request().url());
    const watched = url.searchParams.get('show') === 'watched';
    asked.push(url.search);
    const res = await r.fetch();
    const body = await res.json();
    body.items = body.items.filter((f) => (ACTIVE.indexOf(f.state) >= 0) === watched);
    if (watched) body.incomplete = true;
    else body.next_cursor = body.items[body.items.length - 1].id;
    await r.fulfill({ response: res, json: body });
  });
  await page.goto(fake.url + '#/factories');
  await expect(page.locator('#factories-now li')).toHaveCount(2);
  await expect(page.locator('#factories-now li[data-id="fac_m015"]')).toBeVisible();
  await expect(page.locator('#factories-past li')).toHaveCount(4);
  await expect(page.locator('#factories-incomplete')).toContainText('This list may be missing a factory.');
  await expect(page.locator('#factories-incomplete')).toContainText('Restart Gazpacho');
  await expect(page.locator('#factories-older')).toContainText('Only the newest are shown here.');
  expect(asked.some((q) => /show=watched/.test(q))).toBe(true);
  expect(asked.some((q) => q === '')).toBe(true);
});

test('with the list whole, no warning and no "older" line', async ({ page }, info) => {
  await start15(page, info);
  await page.goto(fake.url + '#/factories');
  await expect(page.locator('#factories-now li')).toHaveCount(2);
  await expect(page.locator('#factories-incomplete')).toHaveCount(0);
  await expect(page.locator('#factories-older')).toHaveCount(0);
});

test('the list: live and starting first, each with its next date first; ended and never-funded apart', async ({ page }, info) => {
  await start15(page, info);
  await page.goto(fake.url + '#/factories');
  const now = page.locator('#factories-now');
  await expect(now.locator('li')).toHaveCount(2);
  // the hosted factory's next date is when its coins come back: the later end
  // of the estimate (a date something happens from), date before block
  await expect(now.locator('li[data-id="fac_h015"]')).toContainText('Plum Street, factory 3');
  await expect(now.locator('li[data-id="fac_h015"]')).toContainText('Sun 20 Dec, about 20:30 (block 334,175) · Coins come back from.');
  await expect(now.locator('li[data-id="fac_h015"]')).toContainText('You host');
  await expect(now.locator('li[data-id="fac_m015"]')).toContainText('Factory ends.');
  const past = page.locator('#factories-past');
  await expect(past.locator('li')).toHaveCount(4);
  await expect(past.locator('li[data-id="fac_a015"]')).toContainText('Never funded; still watched.');
  await expect(past.locator('li[data-id="fac_b015"]')).toContainText('Never funded; no longer watched.');
  await expect(past.locator('li[data-id="fac_x015"]')).toContainText('Can never be funded');
  // a past record always carries its year
  await expect(past.locator('li[data-id="fac_e015"]')).toContainText('Ended Mon 12 Oct 2026.');
});

test('a live member factory: nothing inside, the way out, and dates first with the block as the authority', async ({ page }, info) => {
  await start15(page, info);
  await page.goto(fake.url + '#/factory/fac_m015');
  await expect(page.locator('#factory')).toHaveAttribute('data-state', 'live');
  await expect(page.locator('#factory-yours')).toContainText('Nothing of yours is inside: this build has no channels yet.');
  await expect(page.locator('#factory-yours')).toContainText('At the end your host takes back its coins. You owe nothing and are owed nothing.');
  await expect(page.locator('#leave-alone')).toHaveAttribute('href', '#/factory/fac_m015/leave');
  // "Factory ends" is a date something happens from: the later end (one block per 15 minutes)
  const ends = page.locator('#factory-dates li[data-kind="factory_ends"]');
  await expect(ends).toContainText('Factory ends Thu 31 Dec, about 10:00 (block 335,189), in 4,752 blocks.');
  await ends.getByText('Where this date comes from').click();
  await expect(ends).toContainText('The block is the authority; the time is an estimate, shown at its latest');
});

// OD-16 (b), 2026-12-13: in the wallet, the member's own exit cost in its live factory, with the
// current rate first (2 sat/vB in the fake), then the planning rate and 1, 10 and 50 sat/vB; who pays
// and that it changes. Not for the host's factory, nor an ended or exiting one.
test('a live member factory: its exit cost now and at the fixed rates, paid from the member\'s own funds', async ({ page }, info) => {
  await start15(page, info);
  await page.goto(fake.url + '#/factory/fac_m015');
  const card = page.locator('#factory-exit-cost');
  await expect(card).toContainText('What getting out could cost you in fees');
  await expect(card.locator('#cost-who-pays')).toContainText("These fees come from your own funds, not the host's, and they change with the fee market.");
  await expect(card.locator('#cost-table thead th')).toHaveText(['If', 'Now, at 2 sat/vB', 'At 10 sat/vB (your planning rate)', '1 sat/vB', '10 sat/vB', '50 sat/vB']);
  await expect(card.locator('#cost-row-end td')).toHaveText(['457 sats', '2,337 sats', 'nothing', '2,337 sats', '11,737 sats']);
  await expect(card.locator('#cost-row-shared td')).toHaveText(['457 sats', '2,337 sats', 'nothing', '2,337 sats', '11,737 sats']);
  await expect(card.locator('#cost-row-leave td')).toHaveText(['2,730 sats', '15,306 sats', '137 sats', '15,306 sats', '78,186 sats']);
  await expect(card.locator('#cost-now-missing')).toHaveCount(0);
  await expect(card.locator('#cost-leave')).toHaveText('Leaving alone at your planning rate costs about 15,306 sats, or up to 51,306 sats if someone deliberately delays it.');
  await expect(card.locator('#cost-duty')).toHaveText('If the host does its duty (moves you, or closes your channel itself before the end date), this costs you nothing.');
  // the host's factory and an ended one carry none
  await page.goto(fake.url + '#/factory/fac_h015');
  await expect(page.locator('#factory')).toHaveAttribute('data-state', 'live');
  await expect(page.locator('#factory-exit-cost')).toHaveCount(0);
  await page.goto(fake.url + '#/factory/fac_e015');
  await expect(page.locator('#factory-exit-cost')).toHaveCount(0);
});

test('ended and never-funded factories say what happened and never "over" while still watched', async ({ page }, info) => {
  await start15(page, info);
  await page.goto(fake.url + '#/factory/fac_e015');
  await expect(page.locator('#factory')).toContainText('Ended Mon 12 Oct 2026: your host took back the factory\'s coins at its end date. You were owed nothing, and nothing was lost.');
  await page.goto(fake.url + '#/factory/fac_a015');
  await expect(page.locator('#factory')).toContainText('The host did not fund this lobby in time. Nothing of yours is in it, and nothing was lost. Gazpacho keeps watching in case the funding still appears.');
  await expect(page.locator('#factory')).not.toContainText(/\bover\b|Ended/);
  await page.goto(fake.url + '#/factory/fac_b015');
  await expect(page.locator('#factory')).toContainText('Gazpacho stopped watching this lobby to make room for newer ones. Nothing of yours was in it; if the host funds it after all, nothing in it is yours.');
  await page.goto(fake.url + '#/factory/fac_x015');
  await expect(page.locator('#factory')).toContainText('This lobby can never be funded now: one of the host\'s coins was spent elsewhere. Nothing of yours is in it.');
  await expect(page.locator('#leave-alone')).toHaveCount(0);
});

test('a neighbour left alone: important, never at risk, and the branch can no longer move with the group', async ({ page }, info) => {
  await start15(page, info, ['neighbour-left']);
  await page.goto(fake.url + '#/factory/fac_m015');
  await expect(page.locator('#factory [data-code="branch_partly_on_chain"]')).toContainText('Moving to the next factory with the whole group is no longer possible for this branch.');
  await page.goto(fake.url + '#/');
  const item = page.locator('#todo li[data-code="branch_partly_on_chain"]');
  await expect(item).toContainText('Important');
  await expect(item).toContainText('Nothing of yours is at risk.');
  await expect(page.locator('#alerts [data-code="branch_partly_on_chain"]')).toHaveCount(0);
});

test('the chain servers disagree: never Live on one server\'s word, and dates may come early, never late', async ({ page }, info) => {
  fake = await startFake({ locked: true });
  allow(info, fake);
  await page.clock.setFixedTime(new Date('2026-11-11T22:00:00Z'));
  await signIn(page, fake);
  // the member's story up to the funding, then one server hides it
  await fake.cmd('member-funding');
  await fake.cmd('chain disagree');
  await page.goto(fake.url + '#/factory/fac_2d91');
  await expect(page.locator('#factory')).toHaveAttribute('data-state', 'awaiting_funding');
  await expect(page.locator('#factory')).toContainText('Not live yet: the chain servers do not agree that the funding is confirmed. Gazpacho goes Live only when two operators agree.');
  await expect(page.locator('#factory-dates')).toContainText('Dates are worked out from the clock while the servers disagree, so they may come early, never late.');
  await expect(page.locator('#alerts [data-code="chain_disagree"]')).toBeVisible();
  await fake.cmd('chain agree');
  await expect(page.locator('#factory')).toContainText('Not live yet. Everyone signed.');
});
