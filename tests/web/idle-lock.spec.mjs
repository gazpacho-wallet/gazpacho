// SPDX-License-Identifier: MIT
// The idle lock's words (spec/local-api.md 4.7, 4.10 IL-6, IL-7, IL-D17;
// 11.4), word for word, through the page's own words module and its
// renderers: the pre-Q11 refusal names no reminder and says to start AND
// unlock Gazpacho before the deadline; the waiting sentences per kind; the
// sign-in texts; lock_not_done; the corrected locked headline (revlba M-3,
// revlbb M4). The interface says "password" where the spec says
// "passphrase" (the interface's own word, web_static_check; D-235-9). TEST ONLY.
import { test, expect, startFake, allow, FAKE } from './helpers.mjs';

test.skip(!FAKE, 'GZ_API_FAKE is not set');

let fake;
test.afterEach(() => fake && fake.stop());

const CLAIM = {
  kind: 'payment_claim', payment_id: 'inv_0011223344556677', factory_id: null, amount_sat: 12000,
  deadline: { kind: 'claim_on_chain_by', due_height: 330512, state: 'upcoming' },
};

test('the idle lock and the pre-Q11 refusal, word for word', async ({ page }, info) => {
  fake = await startFake({ locked: true });
  allow(info, fake);
  await page.goto(fake.url);
  await page.waitForFunction(() => window.gz && window.gz.words && window.gz.words.deadlineRefusalText);
  const t = await page.evaluate((claim) => {
    const W = window.gz.words;
    const kinds = ['exit_step', 'fee_short', 'chain_in_doubt', 'signing_round', 'hosting'];
    const other = {};
    for (const k of kinds) other[k] = W.idleItemText({ kind: k, amount_sat: 7000, deadline: { due_height: 400000 } });
    return {
      refusal: W.errorText({ code: 'deadline_pending_unwatched', params: { items: [claim], amount_sat: 12000, deadline_height: 330512, items_digest: 'ab' } }),
      waiting: W.attentionText({ code: 'idle_lock_waiting', params: { after_s: 900, state: 'waiting', waiting_for: [claim] } }),
      waiting5: W.idleWaitingText({ after_s: 300, waiting_for: [{ kind: 'signing_round', lobby_ids: [] }] }),
      notDone: W.attentionText({ code: 'lock_not_done', params: { items: [claim] } }),
      signinWaiting: W.IDLE_WAITING_SIGNIN,
      locked: W.idleLockedText(null),
      headline: W.headline({ wallet: 'locked', watching: { headline: { code: 'payment_secret_released', tier: 'at_risk' }, unlock_by: { height: 330512, at_estimate: 1796353200 } } }),
      duty: W.errorText({ code: 'hosting_duty_pending', params: { factory_ids: [], factories: 1 } }),
      // revlbb L-a: every item undated (the program sends deadline_height null)
      undated: W.errorText({ code: 'deadline_pending_unwatched', params: { items: [
        { kind: 'fee_short', factory_id: null, amount_sat: 1000500, deadline: null, needed_rate_sat_per_kvb: null, held_rate_sat_per_kvb: null },
        { kind: 'chain_in_doubt', factory_id: null, since_at: null }], amount_sat: 1000500, deadline_height: null, items_digest: 'cd' } }),
      undatedExit: W.idleItemText({ kind: 'exit_step', step: null, factory_id: null, amount_sat: 0, deadline: null }),
      undatedClaim: W.idleItemText({ kind: 'payment_claim', payment_id: 'inv_00', factory_id: null, amount_sat: 1000, deadline: null }),
      other,
    };
  }, CLAIM);

  // IL-7: the refusal, with the item's sentence of IL-6
  expect(t.refusal).toMatch(/^Gazpacho cannot lock now\. A payment of 12,000 sat you received must be claimed on chain by block 330,512( \(about [^)]*\))? if your host does not settle it\. /);
  expect(t.refusal).toContain('A locked Gazpacho cannot do this, and cannot remind you to unlock. Stay unlocked until it is done.');
  expect(t.refusal).toContain('If you stop Gazpacho, start it and unlock it with your password before block 330,512: a restarted Gazpacho is locked, and does nothing about this until you unlock it.');
  // no reminder is promised (IL-D14): the only "remind" is "cannot remind you"
  expect(t.refusal.match(/remind/g)).toEqual(['remind']);
  expect(t.refusal).not.toMatch(/notif/i);

  // revlbb L-a: no block known, none named (no "block 0", no "block ?"), and no amount of 0 sat
  expect(t.undated).toBe('Gazpacho cannot lock now. Your host published an old state, and answering it needs a higher fee than Gazpacho holds ready. 1,000,500 sat depend on it. A locked Gazpacho cannot do this, and cannot remind you to unlock. Stay unlocked until it is done. If you stop Gazpacho, start it and unlock it with your password as soon as you can: a restarted Gazpacho is locked, and does nothing about this until you unlock it.');
  expect(t.undatedExit).toBe('leaving a factory needs a step only an unlocked Gazpacho can send.');
  expect(t.undatedClaim).toBe('a payment of 1,000 sat you received must be claimed on chain if your host does not settle it.');
  for (const s of [t.undated, t.undatedExit, t.undatedClaim]) expect(s).not.toMatch(/block|\?| 0 sat/);

  // IL-6: the attention item and its kinds
  expect(t.waiting).toMatch(/^Gazpacho has not locked itself after 15 minutes without use, because a payment of 12,000 sat you received must be claimed on chain by block 330,512/);
  expect(t.waiting).toMatch(/ It locks itself as soon as that is done\.$/);
  expect(t.waiting5).toBe('Gazpacho has not locked itself after 5 minutes without use, because a signing round is still running. It locks itself as soon as that is done.');
  expect(t.other.exit_step).toBe('leaving a factory needs a step only an unlocked Gazpacho can send, by block 400,000. 7,000 sat depend on it.');
  expect(t.other.fee_short).toBe('your host published an old state, and answering it needs a higher fee than Gazpacho holds ready, by block 400,000. 7,000 sat depend on it.');
  expect(t.other.chain_in_doubt).toBe('Gazpacho cannot yet trust what the chain servers say, and something of yours may need it.');
  expect(t.other.signing_round).toBe('a signing round is still running.');
  expect(t.other.hosting).toBe('you are hosting, and a locked host cannot answer its members.');

  // 11.4 lock_not_done names the item
  expect(t.notDone).toMatch(/^Gazpacho did not lock, because a payment of 12,000 sat you received/);
  expect(t.notDone).toMatch(/The wallet stays unlocked\.$/);

  // the sign-in page
  expect(t.signinWaiting).toBe('Gazpacho has not locked itself yet, because something of yours needs it unlocked. Sign in to see what.');
  expect(t.locked).toBe('Locked after 15 minutes without use');

  // 4.7 with IL-D17's second sentence
  expect(t.headline).toBe('Unlock with your password before block 330,512, or a payment you received may be lost. Gazpacho stays locked after a restart, and claims nothing until you unlock it.');

  // D-235-1: the host's refusal is worded
  expect(t.duty).toContain('a locked host cannot answer its members');
});
