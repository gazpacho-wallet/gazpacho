// SPDX-License-Identifier: MIT
// TEST ONLY. The Slice 1 walkthrough's rules for signing a party in again after the idle
// sign-out (slice1-walkthrough.spec.mjs), kept apart so that slice1-idle.spec.mjs can check
// them without a chain.

// The local API's own idle sign-out (local-api.md 4.7): 15 minutes without input.
export const IDLE_DEFAULT_MS = 15 * 60 * 1000;

// The program's line for a session the idle rule ended (ports/api/session.c, through the
// program's "api" log prefix). Only such an end may be healed by signing in again: a session
// that was revoked, replaced or ended early for any other reason fails the walkthrough.
const IDLE_LINE = /api session \d+ signed out \(idle\)/g;
export function idleLines(out) {
  return (String(out || '').match(IDLE_LINE) || []).length;
}

// The most sign-ins one wait of `ms` may need. A page with no input is signed out once per idle
// period, and once more if it was nearly idle when the wait began; never fewer than 3. Past it,
// sessions are ending faster than the idle rule allows, and the wait fails at once.
export function signInCap(ms, idleMs) {
  return Math.max(3, Math.ceil(ms / Math.max(1, idleMs)) + 1);
}

function escapeRe(s) {
  return s.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
}

// The text with every secret replaced by "[password]": the whole value, and each of its words of
// three letters or more, so that a value quoted in part, cut short or re-wrapped is gone too.
export function withoutSecrets(text, secrets) {
  let s = String(text);
  for (const v of secrets) {
    if (!v) continue;
    s = s.split(v).join('[password]');
    for (const w of String(v).split(/\s+/)) {
      if (w.length >= 3) s = s.replace(new RegExp('(?<![A-Za-z0-9])' + escapeRe(w) + '(?![A-Za-z0-9])', 'g'), '[password]');
    }
  }
  return s;
}

// fill() for a password or a word of the check. When the fill fails, Playwright's error text can
// quote the value in its call log; the error is replaced by one with only its first line, the
// value removed, so it never reaches summary.json, walkthrough.log or the reporter's output.
export async function fillSecret(locator, value, what, options) {
  try {
    await locator.fill(value, options);
  } catch (e) {
    const first = String((e && e.message) || e).split('\n')[0].split('Call log')[0].trim();
    throw new Error(`${what}: the field could not be filled (${withoutSecrets(first, [value])})`);
  }
}
