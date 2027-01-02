// SPDX-License-Identifier: MIT
// Every state a channel, a payment or an invoice can have, against what the page says of it: the tables of
// docs/ux/PAYMENT-STATES.md, walked row by row with the fake (rev473a H-1, M-1, M-2). That the tables hold every state of
// the code is ctest program_pay_states's. TEST ONLY.
import fs from 'node:fs';
import { fileURLToPath } from 'node:url';
import { test, expect, startFake, allow, signIn, FAKE } from './helpers.mjs';

test.skip(!FAKE, 'GZ_API_FAKE is not set');

const DOC = fs.readFileSync(fileURLToPath(new URL('../../docs/ux/PAYMENT-STATES.md', import.meta.url)), 'utf8');
function table(name) {
  const part = DOC.split(`<!-- table ${name} -->`)[1].split('\n#')[0];
  return part.split('\n').filter((l) => l.startsWith('|')).slice(2)
    .map((l) => l.trim().replace(/^\||\|$/g, '').split('|').map((c) => c.trim().replaceAll('`', '')));
}
const CHANNELS = table('channels').filter((r) => r[0] !== 'GZ_CST_OVER');
const PAYS = ['live', 'host_offline'];

let fake;
test.afterEach(() => { if (fake) fake.stop(); fake = null; });
async function open(page, info) {
  fake = await startFake({ locked: true, args: ['--payments'] });
  allow(info, fake);
  await signIn(page, fake);
}
const at = (page, r) => page.goto(fake.url + '#/' + r);

// One payment or invoice in the fake, made by its own calls; its id.
async function make(page, sent) {
  return page.evaluate(async (out) => {
    const g = window.gz, call = g.api.call, rid = g.util.requestId();
    if (!out) return (await call('POST', '/invoices', { request_id: rid, amount_sat: 2500, expires_in_s: 3600 })).id;
    const invoice = 'lntbs2500n1fakequz', d = await call('POST', '/payments/decode', { invoice });
    return (await call('POST', '/payments', { request_id: rid, invoice, review_id: d.review_id, confirm_amount_sat: d.amount_sat,
      confirm_total_max_sat: d.fee.total_max_sat, passphrase: out })).id;
  }, sent);
}

test('every state of a channel is shown, with what follows', async ({ page }, info) => {
  await open(page, info);
  expect(CHANNELS.length).toBeGreaterThan(13);
  for (const hidden of ['', ' hidden']) {
    for (const [, state, what, follows] of CHANNELS) {
      await fake.cmd('pay-channel ' + state + hidden);
      await at(page, 'payments');
      const ch = page.locator('#channel');
      await expect(ch).toHaveAttribute('data-state', state);
      await expect(page.locator('#no-channel')).toHaveCount(0);
      await expect(page.locator('#channel-balance')).toHaveText(hidden ? 'Not shown' : '50,000 sats');
      const notice = page.locator('.channel-state');
      if (state === 'live') {
        await expect(notice).toHaveCount(0);
      } else {
        await expect(notice).toContainText(what);
        await expect(notice).toContainText(follows);
      }
      const can = PAYS.includes(state);
      await expect(page.locator('#channel-send')).toHaveCount(can && !hidden ? 1 : 0);
      await expect(page.locator('#channel-receive')).toHaveCount(can && !hidden ? 1 : 0);
      await expect(page.locator('#view a[href="#/pay"]')).toHaveCount(can ? 1 : 0);
      // Home: the channel, never "no channel" and never 0
      await at(page, 'home');
      const home = page.locator('#home-channel');
      await expect(home).toHaveAttribute('data-state', state);
      await expect(page.locator('#money-channel')).toHaveText(hidden ? 'Not shown' : '50,000 sats');
      if (state !== 'live') await expect(home).toContainText(what);
      await expect(page.locator('#view')).not.toContainText('no channels yet');
    }
  }
});

test('a review on a channel that does not pay says the same as the channel', async ({ page }, info) => {
  await open(page, info);
  for (const [, state, what, follows] of CHANNELS.filter((r) => !PAYS.includes(r[1]))) {
    await fake.cmd('pay-channel ' + state);
    await at(page, 'pay');
    await page.getByLabel('Invoice').fill('lntbs2500n1fakequz');
    await page.getByRole('button', { name: 'Look at it' }).click();
    await expect(page.locator('#cannot-pay')).toContainText(what);
    await expect(page.locator('#cannot-pay')).toContainText(follows);
    await expect(page.locator('#pay-now')).toHaveCount(0);
    await at(page, 'home');
  }
});

for (const way of ['sent', 'received']) {
  test(`every state of a payment ${way}`, async ({ page }, info) => {
    await open(page, info);
    const { PASS } = await import('./helpers.mjs');
    await page.waitForTimeout(1100);          // one password check a second (4.3)
    const id = await make(page, way === 'sent' ? PASS : null);
    for (const [state, title, label, says] of table(way)) {
      const head = title.replace('N sats', '2,500 sats');
      await fake.cmd('pay-state ' + state);
      await at(page, 'payment/' + id);
      await expect(page.locator('#payment-state')).toHaveAttribute('data-state', state);
      await expect(page.getByRole('heading', { level: 1 })).toHaveText(head);
      await expect(page.locator('#payment-state')).toContainText(label);
      await expect(page.locator('#payment-text')).toContainText(says);
      if (state === 'failed') {
        // nothing was paid: no fee, no total (rev473a L-1); and nothing "came back" to who never had it (M-2)
        await expect(page.locator('#view')).not.toContainText('Fee to your host');
        await expect(page.locator('#view')).not.toContainText('In all');
      } else {
        await expect(page.locator('#view')).not.toContainText(/fail|not go through|Not paid|nothing from it/i);
      }
      if (way === 'received') await expect(page.locator('#payment-text')).not.toContainText('back');
      await at(page, 'payments');
      await expect(page.locator(`#payment-list li[data-id="${id}"]`)).toContainText(head);
      await expect(page.locator(`#payment-list li[data-id="${id}"]`)).toContainText(label);
    }
    // the channel on the chain: where a payment on its way ends, and no word of a failure
    for (const state of ['pending', 'stuck']) {
      await fake.cmd('pay-state ' + state);
      await fake.cmd('pay-channel on_chain hidden');
      await at(page, 'payment/' + id);
      await expect(page.locator('#payment-text')).toContainText('Your channel is on the chain, so this payment ends there.');
      await expect(page.locator('#view')).not.toContainText(/fail|not go through/i);
      await at(page, 'payments');
      await expect(page.locator(`#payment-list li[data-id="${id}"]`)).toHaveCount(1);
    }
  });
}

test('why a payment came back: the reason, and that the amount is yours again', async ({ page }, info) => {
  await open(page, info);
  const { PASS } = await import('./helpers.mjs');
  await page.waitForTimeout(1100);
  const id = await make(page, PASS);
  const seen = new Set();
  for (const [, refused, failed, says] of table('why')) {
    if (seen.has(failed) || (failed !== 'payment_failed' && refused !== failed)) continue;
    seen.add(failed);
    await fake.cmd('pay-state failed ' + failed);
    await at(page, 'payment/' + id);
    await expect(page.locator('#payment-text')).toContainText('Nothing was paid. The amount is yours again.');
    if (failed !== 'payment_failed') await expect(page.locator('#payment-text')).toContainText(says);
    await at(page, 'payments');
  }
  expect(seen.size).toBeGreaterThan(6);
});

test('every state of an invoice', async ({ page }, info) => {
  await open(page, info);
  const id = await make(page, null);
  for (const [state, label, says] of table('invoices')) {
    await fake.cmd('pay-state ' + state);
    await at(page, 'invoice/' + id);
    await expect(page.locator('#invoice-state')).toHaveAttribute('data-state', state);
    await expect(page.locator('#invoice-state')).toContainText(label);
    await expect(page.locator('#invoice-state')).toContainText(says);
    await expect(page.locator('#invoice-text')).toHaveCount(state === 'open' ? 1 : 0);
    await at(page, 'payments');
  }
  // a try that did not arrive: the invoice stays in sight and can be paid, and both pages say what is true (M-2)
  await fake.cmd('pay-state failed');
  await at(page, 'payments');
  await expect(page.locator('#open-invoices li')).toHaveCount(1);
  await expect(page.locator('#open-invoices')).toContainText('The last try did not arrive. It can still be paid.');
  await at(page, 'payment/' + id);
  await page.locator('#payment-invoice').click();
  await expect(page.locator('#invoice-state')).toHaveAttribute('data-state', 'open');
  await expect(page.locator('#invoice-state')).toContainText('you have received nothing from it. It can still be paid.');
  await expect(page.locator('#invoice-text')).toHaveValue(/^lntbs2500n1fake/);
  await fake.cmd('pay-in');
  await expect(page.locator('#invoice-state')).toHaveAttribute('data-state', 'done');
  // an open one on a channel that does not pay
  await make(page, null);
  await fake.cmd('pay-channel closing');
  await at(page, 'payments');
  await expect(page.locator('#open-invoices')).toContainText('Nobody can pay it now.');
});
