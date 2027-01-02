// SPDX-License-Identifier: MIT
// The wallet's figures on Home, Hosting and Settings (spec/local-api.md 18,
// `state`): what is not known is said in words, never as 0 or "?"; a partly
// read wallet says so, both ways; change from a funding that is not deep enough
// to use is set aside with its reason. Against the fake. TEST ONLY.
import { test, expect, startFake, allow, signIn, FAKE } from './helpers.mjs';

test.skip(!FAKE, 'GZ_API_FAKE is not set');

let fake;
test.afterEach(() => fake && fake.stop());
async function start(page, info, shows) {
  fake = await startFake({ locked: true });
  allow(info, fake);
  await fake.cmd('wallet-shows ' + shows);
  await signIn(page, fake);
}
async function card(page, route, id) {
  await page.goto(fake.url + '#/' + route);
  const c = page.locator(id);
  await expect(c).toBeVisible();
  return c;
}
const PAGES = [['host', '#host-coins'], ['settings', '#onchain']];

for (const [shows, words] of [['not-open', 'This does not mean it owns nothing.'], ['scanning', 'Gazpacho is still reading this wallet\'s coins.']]) {
  test(`${shows}: no page gives a figure, and each says it is not known`, async ({ page }, info) => {
    await start(page, info, shows);
    await expect(page.locator('#money-free')).toHaveText('not known yet');
    for (const [route, id] of PAGES) {
      const c = await card(page, route, id);
      await expect(c.locator('[data-wallet-unknown]')).toContainText('Not known yet.');
      await expect(c.locator('[data-wallet-unknown]')).toContainText(words);
      await expect(c.locator('dl.facts')).toHaveCount(0);
      await expect(c).not.toContainText('sats');
    }
    await page.goto(fake.url + '#/host');
    await expect(page.locator('#host-coins')).toHaveAttribute('data-free-sat', '');
  });
}

test('incomplete: more may be owned than is shown, and a figure may be too high', async ({ page }, info) => {
  await start(page, info, 'incomplete');
  for (const [route, id] of PAGES) {
    const c = await card(page, route, id);
    await expect(c).toContainText('42,000,000 sats');
    await expect(c).toContainText('Not all coins were read.');
    await expect(c).toContainText('so it may own more than is shown. A figure may also be too high, if a coin moved during the read.');
  }
});

test('known: the figures alone; change not yet deep enough is set aside with its reason', async ({ page }, info) => {
  await start(page, info, 'known');
  for (const [route, id] of PAGES) {
    const c = await card(page, route, id);
    await expect(c).toContainText('42,000,000 sats');
    await expect(c).not.toContainText('Not all coins were read.');
    await expect(c).not.toContainText('too high');
    await expect(c).not.toContainText('Not up to date.');
    await expect(c).not.toContainText('not listed');
    await expect(c).not.toContainText('from a funding');
  }
  await fake.cmd('wallet-shows waiting');
  await page.goto(fake.url + '#/');
  await expect(page.locator('#money-free')).toHaveText('41,910,000 sats');
  await expect(page.locator('body')).toContainText('or change, or coins back, from a funding: free once it is a few blocks deep and no other funding is under way.');
  for (const [route, id] of PAGES) {
    const c = await card(page, route, id);
    await expect(c).toContainText('41,910,000 sats');
    await expect(c).toContainText('90,000 sats of it is change, or coins back, from a funding: free once it is a few blocks deep and no other funding is under way.');
  }
});

test('behind: the figures, what is not confirmed, and that a read is still to come', async ({ page }, info) => {
  await start(page, info, 'behind');
  await expect(page.locator('#money-free')).toHaveText('41,910,000 sats');
  await expect(page.locator('.money')).toContainText('Coins not confirmed yet are not counted here: see Settings.');
  await expect(page.locator('body')).toContainText('Not up to date.');
  for (const [route, id] of PAGES) {
    const c = await card(page, route, id);
    await expect(c).toContainText('Not up to date.');
    await expect(c).toContainText('41,910,000 sats');
    await expect(c.locator('dl.facts')).toContainText('Not confirmed yet');
    await expect(c.locator('dl.facts')).toContainText('7,000 sats');
  }
  await expect(page.locator('#onchain')).toContainText('1 coin, and more not listed');
  await expect(page.locator('#onchain')).toContainText('once no funding is under way.');
  await expect(page.locator('body')).not.toContainText('The chain server did not answer');
});

test('no-server: the read failed, and no funding is named as the cause', async ({ page }, info) => {
  await start(page, info, 'no-server');
  await expect(page.locator('body')).toContainText('The chain server did not answer as it should when it was last asked; Gazpacho keeps asking.');
  await expect(page.locator('body')).not.toContainText('It does this by itself');
  for (const [route, id] of PAGES) {
    const c = await card(page, route, id);
    await expect(c).toContainText('Not up to date.');
    await expect(c).toContainText('The chain server did not answer as it should');
    await expect(c).toContainText('A figure may also be too high, if a coin moved during the last read.');
    await expect(c).not.toContainText('It does this by itself');
    await expect(c).toContainText('41,910,000 sats');
  }
});

test('coin-spent: a figure may be too high too, and no funding is named as the cause', async ({ page }, info) => {
  await start(page, info, 'coin-spent');
  await expect(page.locator('body')).toContainText('so a figure may be too high or too low until the next read.');
  for (const [route, id] of PAGES) {
    const c = await card(page, route, id);
    await expect(c).toContainText('Not up to date.');
    await expect(c).toContainText('so a figure may be too high or too low until the next read.');
    await expect(c).not.toContainText('may be missing');
    await expect(c).not.toContainText('It does this by itself');   // the notice's own sentence; Hosting always says when new coins show
    await expect(c).toContainText('41,910,000 sats');
  }
});
