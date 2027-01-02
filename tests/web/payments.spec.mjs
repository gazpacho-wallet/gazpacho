// SPDX-License-Identifier: MIT
// The payment screens (spec/local-api.md 17): the balance, pay, receive and the list, against the fake with
// --payments; and a program that does not serve the calls, where no link to them is shown. TEST ONLY.
import { test, expect, startFake, allow, signIn, FAKE, PASS } from './helpers.mjs';

test.skip(!FAKE, 'GZ_API_FAKE is not set');

const GOOD = 'lntbs2500n1fakequz'; // the fake's invoice: 2,500 sat, a fee of 2 (fake_pay.c)
let fake;
test.afterEach(() => { if (fake) fake.stop(); fake = null; });

async function open(page, info, args = ['--payments']) {
  fake = await startFake({ locked: true, args });
  allow(info, fake);
  await signIn(page, fake);
}

async function look(page, invoice) {
  await page.goto(fake.url + '#/pay');
  await page.getByLabel('Invoice').fill(invoice);
  await page.getByRole('button', { name: 'Look at it' }).click();
}

async function confirm(page, pass = PASS) {
  await page.waitForTimeout(1100);        // one password check a second (4.3)
  const dlg = page.getByRole('dialog');
  await dlg.getByLabel('Password').fill(pass);
  await dlg.getByRole('button', { name: 'Pay', exact: true }).click();
}

test('a program without the payment calls shows no link and says so', async ({ page }, info) => {
  await open(page, info, []);
  await expect(page.locator('#money-free')).toBeVisible();
  await expect(page.locator('[data-nav="payments"]:visible')).toHaveCount(0);
  await expect(page.locator('#money-channel')).toHaveCount(0);
  for (const r of ['payments', 'pay', 'receive', 'payment/pay_1', 'invoice/inv_1']) {
    await page.goto(fake.url + '#/' + r);
    await expect(page.locator('#payments-absent')).toBeVisible();
  }
});

test('the balance, on Home and with the payments', async ({ page }, info) => {
  await open(page, info);
  await expect(page.locator('#money-channel')).toHaveText('50,000 sats');
  await page.locator('[data-nav="payments"]:visible').first().click();
  await expect(page.getByRole('heading', { level: 1, name: 'Payments' })).toBeVisible();
  await expect(page.locator('#channel-balance')).toHaveText('50,000 sats');
  await expect(page.locator('#channel-send')).toHaveText('50,000 sats');
  await expect(page.locator('#channel-receive')).toHaveText('150,000 sats');
  await expect(page.getByText('None yet.')).toBeVisible();
  await fake.cmd('pay-offline');
  await expect(page.getByText('Your host is not connected.')).toBeVisible();
  await fake.cmd('pay-none');
  await expect(page.getByText('You have no channel yet.')).toBeVisible();
  await page.goto(fake.url + '#/home');
  await expect(page.locator('#home-no-channel')).toContainText('You have no channel yet.');
  await expect(page.locator('#view')).not.toContainText('This build has no channels yet');
});

test('a second channel is listed too, with its amount and its state', async ({ page }, info) => {
  await open(page, info);
  await fake.cmd('pay-other on_chain');
  await page.goto(fake.url + '#/payments');
  const other = page.locator('.other-channel');
  await expect(other).toContainText('7,000 sats');
  await expect(other).toContainText('Your channel is on the chain.');
  await expect(page.locator('#channel-balance')).toHaveText('50,000 sats');
  await page.goto(fake.url + '#/home');
  await expect(page.locator('#home-channel')).toContainText('You have 1 other channel.');
});

// An answer held back: the payment is made in the fake, the page waits for it until `give` is called.
async function heldBack(page) {
  let give, asked;
  const sent = new Promise((r) => { asked = r; });
  const gate = new Promise((r) => { give = r; });
  await page.route('**/api/v1/payments', async (route) => {
    if (route.request().method() !== 'POST') return route.continue();
    const answer = await route.fetch();
    asked();
    await gate;
    return route.fulfill({ response: answer }).catch(() => {});
  });
  return { give, sent };
}

test('before Pay is pressed Cancel and Escape cancel: nothing is sent', async ({ page }, info) => {
  await open(page, info);
  await look(page, GOOD);
  const posts = [];
  page.on('request', (q) => { if (q.method() === 'POST' && q.url().endsWith('/payments')) posts.push(q.url()); });
  for (const how of ['Cancel', 'Escape']) {
    await page.getByRole('button', { name: 'Pay 2,500 sats' }).click();
    const dlg = page.getByRole('dialog');
    await dlg.getByLabel('Password').fill(PASS);
    if (how === 'Escape') await page.keyboard.press('Escape');
    else await dlg.getByRole('button', { name: 'Cancel' }).click();
    await expect(dlg).toHaveCount(0);
    await expect(page.locator('.asked')).toHaveCount(0);
    await expect(page.locator('#pay-msg')).toBeEmpty();
    await expect(page.getByRole('button', { name: 'Pay 2,500 sats' })).toBeEnabled();
  }
  expect(posts).toEqual([]);
  await page.goto(fake.url + '#/payments');
  await expect(page.getByText('None yet.')).toBeVisible();
});

for (const how of ['Close', 'Escape']) {
  test(`after Pay is pressed ${how} says that the payment goes on, and leads to it`, async ({ page }, info) => {
    await open(page, info);
    await look(page, GOOD);
    const { give, sent } = await heldBack(page);
    await page.getByRole('button', { name: 'Pay 2,500 sats' }).click();
    await confirm(page);
    await sent;
    const dlg = page.getByRole('dialog');
    await expect(dlg).toContainText('Closing this box does not stop it.');
    await expect(dlg.getByRole('button', { name: 'Cancel' })).toHaveCount(0);
    if (how === 'Escape') await page.keyboard.press('Escape');
    else await dlg.getByRole('button', { name: 'Close' }).click();
    await expect(dlg).toHaveCount(0);
    await expect(page.locator('.asked')).toHaveAttribute('data-state', 'going');
    await expect(page.locator('#pay-asked')).toContainText('Your payment of 2,500 sats goes on.');
    await expect(page.locator('#pay-now')).toBeDisabled();
    give();
    // the bill is still there: the page goes to the payment itself
    await expect(page.locator('#payment-state')).toHaveAttribute('data-state', 'pending');
    await page.goto(fake.url + '#/payments');
    await expect(page.locator('#payment-list li')).toHaveCount(1);
    await expect(page.locator('.asked')).toHaveCount(0);
  });
}

test('a payment whose box was closed, left for another page: said there, with a way to it', async ({ page }, info) => {
  await open(page, info);
  await look(page, GOOD);
  const { give, sent } = await heldBack(page);
  await page.getByRole('button', { name: 'Pay 2,500 sats' }).click();
  await confirm(page);
  await sent;
  await page.getByRole('dialog').getByRole('button', { name: 'Close' }).click();
  await page.goto(fake.url + '#/home');
  await expect(page.locator('#pay-asked')).toContainText('goes on');
  give();
  await expect(page.locator('.asked')).toHaveAttribute('data-state', 'made');
  await page.locator('.asked-payment').click();
  await expect(page.locator('#payment-state')).toBeVisible();
  await page.goto(fake.url + '#/home');
  await expect(page.locator('#money-channel')).toBeVisible();
  await expect(page.locator('.asked')).toHaveCount(0);
});

for (const [code, state, says] of [['already_paid', 'refused', 'was not made'], ['node_busy', 'not_known', 'does not know yet']]) {
  test(`a payment whose box was closed and that ends in ${code}: said as it is`, async ({ page }, info) => {
    await open(page, info);
    await look(page, GOOD);
    let give;
    const gate = new Promise((r) => { give = r; });
    await page.route('**/api/v1/payments', async (route) => {
      if (route.request().method() !== 'POST') return route.continue();
      await gate;
      return route.fulfill({ status: code === 'node_busy' ? 503 : 409, contentType: 'application/json',
        body: JSON.stringify({ code, message: 'A sentence.', params: {}, field: null }) });
    });
    await page.getByRole('button', { name: 'Pay 2,500 sats' }).click();
    await confirm(page);
    await page.getByRole('dialog').getByRole('button', { name: 'Close' }).click();
    await page.goto(fake.url + '#/payments');
    give();
    await expect(page.locator('.asked')).toHaveAttribute('data-state', state);
    await expect(page.locator('#pay-asked')).toContainText(says);
    await page.locator('#pay-asked').getByRole('button', { name: 'OK' }).click();
    await expect(page.locator('.asked')).toHaveCount(0);
  });
}

// The first answer is lost though the payment was made; what comes after is `then`'s.
async function firstLost(page, then) {
  let n = 0;
  await page.route('**/api/v1/payments', async (route) => {
    if (route.request().method() !== 'POST') return route.continue();
    if (n++) return then(route);
    await route.fetch();
    return route.abort();
  });
  await page.getByRole('button', { name: 'Pay 2,500 sats' }).click();
  await confirm(page);
  await expect(page.locator('#pay-msg')).toContainText('It may have been done.');
}

// rev473b M-1: after a lost answer nothing but the payment itself says how it ended.
for (const code of ['wrong_passphrase', 'rate_limited', 'review_expired']) {
  test(`after a lost answer a press refused with ${code} never says that nothing was paid`, async ({ page }, info) => {
    await open(page, info);
    await look(page, GOOD);
    let give, asked;
    const gate = new Promise((r) => { give = r; });
    const sent = new Promise((r) => { asked = r; });
    await firstLost(page, async (route) => {
      asked();
      await gate;
      return route.fulfill({ status: code === 'wrong_passphrase' ? 401 : code === 'rate_limited' ? 429 : 409, contentType: 'application/json',
        body: JSON.stringify({ code, message: 'A sentence.', params: code === 'rate_limited' ? { retry_after_s: 1 } : {}, field: null }) });
    });
    await page.getByRole('button', { name: 'Pay 2,500 sats' }).click();
    await confirm(page);
    await sent;
    await page.getByRole('dialog').getByRole('button', { name: 'Close' }).click();
    await page.goto(fake.url + '#/payments');
    await expect(page.locator('.asked')).toHaveAttribute('data-state', 'going');
    give();
    await expect(page.locator('.asked')).toHaveAttribute('data-state', 'not_known');
    await expect(page.locator('.asked')).not.toContainText(/was not made|Nothing was done|not right/);
    await expect(page.locator('#payment-list li')).toHaveCount(1);
  });
}

test('after a lost answer Cancel leaves it said that it may have been paid', async ({ page }, info) => {
  await open(page, info);
  await look(page, GOOD);
  await firstLost(page, (route) => route.continue());
  for (const how of ['Cancel', 'Escape']) {
    await page.getByRole('button', { name: 'Pay 2,500 sats' }).click();
    await expect(page.getByRole('dialog')).toBeVisible();
    if (how === 'Escape') await page.keyboard.press('Escape');
    else await page.getByRole('dialog').getByRole('button', { name: 'Cancel' }).click();
    await expect(page.locator('#pay-msg')).toContainText('It may have been done.');
  }
  await page.getByRole('button', { name: 'Pay 2,500 sats' }).click();
  await confirm(page);
  await expect(page.locator('#payment-state')).toBeVisible();
});

test('two payments whose boxes were closed: each keeps its own notice', async ({ page }, info) => {
  await open(page, info);
  await page.route('**/api/v1/payments', (route) => (route.request().method() === 'POST' ? undefined : route.continue()));   // never answered
  for (const [inv, sum] of [[GOOD, '2,500 sats'], ['lntbs1200n1fakequz', '1,200 sats']]) {
    await look(page, inv);
    await page.getByRole('button', { name: 'Pay ' + sum }).click();
    await confirm(page);
    await page.getByRole('dialog').getByRole('button', { name: 'Close' }).click();
    await expect(page.locator('#pay-asked')).toContainText(`Your payment of ${sum} goes on.`);
    await page.goto(fake.url + '#/payments');
  }
  await expect(page.locator('.asked')).toHaveCount(2);
});

test('a session that ends with a payment under way: said after the next sign-in', async ({ page }, info) => {
  await open(page, info);
  await look(page, GOOD);
  const { give, sent } = await heldBack(page);
  await page.getByRole('button', { name: 'Pay 2,500 sats' }).click();
  await confirm(page);
  await sent;
  await page.evaluate(() => window.gz.api.signOut());      // as by another tab, or the wallet's own lock
  await expect(page.getByRole('dialog')).toHaveCount(0);
  await expect(page.getByLabel('Password', { exact: true })).toBeVisible();
  give();
  await page.waitForTimeout(1100);
  await page.getByLabel('Password', { exact: true }).fill(PASS);
  await page.getByRole('button', { name: /^(Unlock|Sign in)$/ }).click();
  await expect(page.locator('.asked')).toHaveAttribute('data-state', /made|not_known/);
  await page.goto(fake.url + '#/payments');
  await expect(page.locator('#pay-asked')).toContainText('2,500 sats');
  await expect(page.locator('#payment-list li')).toHaveCount(1);
});

test('the factory its channel is in says so, and never that nothing is inside', async ({ page }, info) => {
  await open(page, info);
  await fake.cmd('s15');                     // its factories: a member's live one
  await fake.cmd('pay-factory fac_m015');
  await fake.cmd('pay-channel stopped');
  await page.goto(fake.url + '#/factory/fac_m015');
  await expect(page.locator('#factory-channel')).toContainText('It holds 50,000 sats.');
  await expect(page.locator('#factory-channel')).toContainText('Your channel is stopped.');
  await expect(page.locator('#factory-yours')).not.toContainText('no channels yet');
  // one that may be this factory's, or another's: never "nothing"; and one that is another's
  await fake.cmd('pay-factory -');
  await expect(page.locator('#factory-yours')).toContainText('cannot tell here whether it is in this factory');
  await fake.cmd('pay-factory fac_other');
  await expect(page.locator('#factory-yours')).toContainText('You have no channel in this factory');
});

test('pay: look first, confirm with the password, then follow it', async ({ page }, info) => {
  await open(page, info);
  await look(page, GOOD);
  const bill = page.locator('#bill');
  await expect(bill).toContainText('2,500 sats');
  await expect(bill).toContainText('2,502 sats');
  // the sender's note: text, marked as not ours, never markup
  await expect(page.locator('#pay-note bdi')).toHaveText('<img src=x onerror=alert(1)> Two coffees');
  await expect(page.locator('#view img')).toHaveCount(0);
  // another text: what was looked at is gone
  await page.getByLabel('Invoice').fill(GOOD + 'x');
  await expect(bill).toHaveCount(0);
  await page.getByRole('button', { name: 'Look at it' }).click();
  await page.getByRole('button', { name: 'Pay 2,500 sats' }).click();
  await confirm(page, 'not the password');
  await expect(page.getByRole('dialog')).toContainText('That password is not right');
  await expect(page.getByRole('dialog').getByRole('button', { name: 'Pay', exact: true })).toBeEnabled({ timeout: 15000 });
  await confirm(page);
  await expect(page.locator('#payment-state')).toHaveAttribute('data-state', 'pending');
  await page.goto(fake.url + '#/payments');
  await expect(page.locator('#channel-balance')).toHaveText('47,498 sats');
  await expect(page.locator('#channel-sending')).toContainText('2,502 sats');
  await expect(page.locator('#payment-list li')).toHaveCount(1);
  // the event redraws the list
  await fake.cmd('pay-done');
  await expect(page.locator('#payment-list li')).toHaveAttribute('data-state', 'done');
  await expect(page.locator('#channel-sending')).toHaveCount(0);
});

test('a payment that fails comes back, and says so', async ({ page }, info) => {
  await open(page, info);
  await look(page, GOOD);
  await page.getByRole('button', { name: 'Pay 2,500 sats' }).click();
  await confirm(page);
  await expect(page.locator('#payment-state')).toHaveAttribute('data-state', 'pending');
  await fake.cmd('pay-stuck');
  await expect(page.locator('#payment-state')).toContainText('longer than it should');
  await fake.cmd('pay-fail');
  await expect(page.locator('#payment-state')).toContainText('The amount is yours again.');
  await page.goto(fake.url + '#/payments');
  await expect(page.locator('#channel-balance')).toHaveText('50,000 sats');
});

test('what cannot be paid: a reason in words, both numbers, no button to pay', async ({ page }, info) => {
  await open(page, info);
  const no = page.locator('#cannot-pay');
  await look(page, 'hello');
  await expect(no).toContainText('not a whole Lightning invoice');
  await expect(page.locator('#pay-now')).toHaveCount(0);
  await look(page, 'lntbs60000n1fakequz');
  await expect(no).toContainText('60,060 sats');
  await expect(no).toContainText('50,000 sats');
  for (const code of ['expired', 'wrong_network', 'host_offline', 'not_live', 'already_paid', 'too_many_pending', 'maybe_paid', 'expires_too_late',
    'too_close_to_end', 'below_payment_min', 'above_payment_max', 'over_routing_limit', 'records_full', 'wallet_locking', 'channel_refused']) {
    await fake.cmd('pay-reason ' + code);
    await look(page, GOOD);
    await expect(no).toHaveAttribute('data-code', code);
    await expect(no).not.toContainText('does not know');
    await expect(no).not.toContainText('_');
    await expect(page.locator('#pay-now')).toHaveCount(0);
  }
});

test('a payment refused at the last moment is said on the page', async ({ page }, info) => {
  await open(page, info);
  await look(page, GOOD);
  await fake.cmd('pay-refuse already_paid');
  await page.getByRole('button', { name: 'Pay 2,500 sats' }).click();
  await confirm(page);
  await expect(page.locator('#pay-msg')).toContainText('never paid twice');
  // the review is used: the way on is a new look, not the old button and not a word about its age (rev473a N-1)
  await expect(page.locator('#pay-now')).toHaveCount(0);
  await fake.cmd('pay-refuse -');
  await page.getByRole('button', { name: 'Look at it again' }).click();
  await expect(page.locator('#pay-now')).toBeEnabled();
  await expect(page).toHaveURL(/#\/pay$/);
});

test('an answer that is lost: pressed again, one payment', async ({ page }, info) => {
  await open(page, info);
  await look(page, GOOD);
  let lost = 0;
  const ids = [];
  await page.route('**/api/v1/payments', async (route) => {
    if (route.request().method() !== 'POST') return route.continue();
    ids.push(JSON.parse(route.request().postData()).request_id);
    if (lost++) return route.continue();
    await route.fetch();
    return route.abort();
  });
  await page.getByRole('button', { name: 'Pay 2,500 sats' }).click();
  await confirm(page);
  await expect(page.locator('#pay-msg')).toContainText('nothing is done twice');
  await page.getByRole('button', { name: 'Pay 2,500 sats' }).click();
  await confirm(page);
  await expect(page.locator('#payment-state')).toBeVisible();
  expect(ids.length).toBe(2);
  expect(ids[0]).toBe(ids[1]);
  await page.goto(fake.url + '#/payments');
  await expect(page.locator('#payment-list li')).toHaveCount(1);
});

test('receive: an invoice, its text, and the payment that comes in', async ({ page }, info) => {
  await open(page, info);
  await page.goto(fake.url + '#/receive');
  await expect(page.getByText('Keep the app open.')).toBeVisible();
  await page.getByRole('button', { name: 'Make an invoice' }).click();
  await expect(page.locator('#receive-out')).toContainText('Type an amount.');
  await page.getByLabel('Amount in sats').fill('150001');
  await page.getByRole('button', { name: 'Make an invoice' }).click();
  await expect(page.locator('#receive-out')).toContainText('150,000 sats');
  await page.getByLabel('Amount in sats').fill('1200');
  await page.getByLabel('Good for').selectOption('86400');
  await page.getByRole('button', { name: 'Make an invoice' }).click();
  await expect(page.locator('#invoice-text')).toHaveValue(/^lntbs1200n1fake/);
  await expect(page.locator('#invoice-state')).toHaveAttribute('data-state', 'open');
  await fake.cmd('pay-in');
  await expect(page.locator('#invoice-state')).toHaveAttribute('data-state', 'done');
  await page.goto(fake.url + '#/payments');
  await expect(page.locator('#channel-balance')).toHaveText('51,200 sats');
  await page.getByRole('button', { name: 'Sent', exact: true }).click();
  await expect(page.getByText('None yet.')).toBeVisible();
  await page.getByRole('button', { name: 'Received', exact: true }).click();
  await expect(page.locator('#payment-list li')).toHaveCount(1);
  await page.locator('#payment-list a').click();
  await expect(page.getByRole('heading', { level: 1, name: 'Received 1,200 sats' })).toBeVisible();
});

test('the screens fit a phone', async ({ page }, info) => {
  await page.setViewportSize({ width: 360, height: 740 });
  await open(page, info);
  await look(page, GOOD);
  await expect(page.locator('#bill')).toBeVisible();
  for (const r of ['pay', 'payments', 'receive']) {
    await page.goto(fake.url + '#/' + r);
    await expect(page.locator('h1')).toBeVisible();
    expect(await page.evaluate(() => document.documentElement.scrollWidth <= window.innerWidth)).toBe(true);
  }
});
