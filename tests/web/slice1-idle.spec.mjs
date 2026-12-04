// SPDX-License-Identifier: MIT
// TEST ONLY. The Slice 1 walkthrough's sign-in-again rules (slice1-idle.mjs), without a chain:
// only the idle rule's own log line lets a party sign in again, one wait signs in a bounded
// number of times, and a failed password fill never carries the value in its error.
import { test, expect } from '@playwright/test';
import { IDLE_DEFAULT_MS, fillSecret, idleLines, signInCap, withoutSecrets } from './slice1-idle.mjs';

const PASS = 'tundra ladder cobalt pepper orbit meadow';

test('only the idle rule\'s own line counts as an idle sign-out', () => {
  expect(idleLines('')).toBe(0);
  expect(idleLines(undefined)).toBe(0);
  const out = [
    '2026-12-04T01:00:00Z api session 3 signed out (idle)',
    '2026-12-04T01:00:01Z api session 4 signed out (revoked)',
    '2026-12-04T01:00:02Z api session 5 replaced',
    '2026-12-04T01:00:03Z api session signed out (idle)',
    '2026-12-04T01:15:00Z api session 12 signed out (idle)',
  ].join('\n');
  expect(idleLines(out)).toBe(2);
});

test('one wait signs in again a bounded number of times', () => {
  expect(IDLE_DEFAULT_MS).toBe(900000);
  // the regtest rehearsal: a 15-minute wait with a 3-minute idle sign-out
  expect(signInCap(900000, 180000)).toBe(6);
  // a short wait never allows fewer than 3
  expect(signInCap(120000, IDLE_DEFAULT_MS)).toBe(3);
  // signet's burial wait: 3 hours, signed out every 15 minutes with no input
  expect(signInCap(10800000, IDLE_DEFAULT_MS)).toBe(13);
  expect(signInCap(1000, 0)).toBeGreaterThanOrEqual(3);
});

test('a password is removed from error text, whole or in part', () => {
  const t = withoutSecrets(`fill("${PASS}") failed; cobalt and orbit; ${PASS.slice(0, 12)}`, [PASS]);
  for (const w of PASS.split(' ')) expect(t.includes(w), w).toBe(false);
  expect(t).toContain('[password]');
  // other words are left alone, also those holding a password word inside them
  expect(withoutSecrets('cobalts and the field', [PASS])).toBe('cobalts and the field');
  expect(withoutSecrets('nothing here', ['', null])).toBe('nothing here');
});

test('a fill that fails gives an error without the value', async () => {
  const failing = { fill: async (v) => { throw new Error(`locator.fill: Element is not editable\nCall log:\n  - fill("${v}")`); } };
  const e = await fillSecret(failing, PASS, 'host: sign in again').then(() => null, (x) => x);
  expect(e).not.toBeNull();
  expect(e.message).toContain('host: sign in again: the field could not be filled');
  expect(e.message).toContain('Element is not editable');
  for (const w of PASS.split(' ')) expect(e.message.includes(w), w).toBe(false);
});

test('a real fill on a field that never becomes editable: the value is not in the error', async ({ page }) => {
  await page.setContent('<label>Password <input type="password" readonly></label>');
  const e = await fillSecret(page.getByLabel('Password', { exact: true }), PASS, 'm1: sign in again', { timeout: 1500 })
    .then(() => null, (x) => x);
  expect(e).not.toBeNull();
  expect(e.message).toContain('m1: sign in again: the field could not be filled');
  for (const w of PASS.split(' ')) expect(e.message.includes(w), w).toBe(false);
  expect(String(e.stack).includes(PASS)).toBe(false);
});

test('a fill that works types the value', async ({ page }) => {
  await page.setContent('<label>Password <input type="password"></label>');
  await fillSecret(page.getByLabel('Password', { exact: true }), PASS, 'host: sign in');
  expect(await page.getByLabel('Password', { exact: true }).inputValue()).toBe(PASS);
});
