// SPDX-License-Identifier: MIT
// Settings > Diagnostics (spec/diagnostics.md 11.1): the switch with its
// source, the writer's state, the record (empty in the fake), and Erase with
// the words of B-L4. TEST ONLY: against gz-api-fake, which keeps the mode only.
import { test, expect, startFake, allow, signIn, FAKE } from './helpers.mjs';

test.skip(!FAKE, 'GZ_API_FAKE is not set');

let fake;
test.afterEach(() => fake && fake.stop());

test('diagnostics: turned on and off from Settings, the record read, erased after the warning', async ({ page }, info) => {
  fake = await startFake({ locked: true });
  allow(info, fake);
  await signIn(page, fake);
  await page.goto(fake.url + '#/settings');
  await page.locator('#diag-link').getByRole('link', { name: 'Open diagnostics' }).click();
  await expect(page).toHaveURL(/#\/settings\/diagnostics$/);

  const state = page.locator('#diag-state');
  await expect(state).toContainText('NowOff');
  await expect(state).toContainText('WriterOff');
  await expect(page.locator('#diag-entries')).toHaveText('Nothing recorded yet.');

  // On for an hour: the program says on, by the person, writing.
  const patched = page.waitForRequest((r) => r.method() === 'PATCH' && r.url().endsWith('/api/v1/settings/diagnostics'));
  await state.getByRole('button', { name: 'On for 1 hour' }).click();
  expect((await patched).postDataJSON()).toEqual({ mode: '1h' });
  await expect(page.locator('#diag-state')).toContainText('turned on by you');
  await expect(page.locator('#diag-state')).toContainText('WriterWriting');
  await expect(page.locator('#diag-state').getByRole('button', { name: 'On for 1 hour' })).toHaveCount(0);

  // A filter goes into the query, plain.
  await page.locator('#diag-type').fill('net.recv');
  await page.locator('#diag-component').selectOption('net');
  const read = page.waitForRequest((r) => r.url().includes('/api/v1/diagnostics/entries'));
  await page.locator('#diag-record').getByRole('button', { name: 'Show', exact: true }).click();
  const q = new URL((await read).url()).searchParams;
  expect([q.get('type'), q.get('component'), q.get('level')]).toEqual(['net.recv', 'net', null]);

  // Off.
  await page.locator('#diag-state').getByRole('button', { name: 'Turn off' }).click();
  await expect(page.locator('#diag-state')).toContainText('NowOff');

  // Erase: the warning first, Cancel sends nothing; Erase sends the echo.
  let erases = 0;
  page.on('request', (r) => { if (r.url().endsWith('/api/v1/diagnostics/erase')) erases++; });
  await page.locator('#diag-erase').click();
  const dlg = page.locator('dialog');
  await expect(dlg).toContainText("Copies of this device's files made elsewhere, such as a disk backup, can still be read with your password or your 24 words.");
  await dlg.getByRole('button', { name: 'Cancel' }).click();
  expect(erases).toBe(0);
  await page.locator('#diag-erase').click();
  const erased = page.waitForRequest((r) => r.url().endsWith('/api/v1/diagnostics/erase'));
  await page.locator('dialog').getByRole('button', { name: 'Erase' }).click();
  expect((await erased).postDataJSON()).toEqual({ confirm: 'erase_diagnostics' });
  await expect(page.locator('#toasts')).toContainText('Erased 0 files.');
  expect(erases).toBe(1);
});
