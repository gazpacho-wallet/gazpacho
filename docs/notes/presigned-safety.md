# Pre-signed safety actions: what runs while the wallet is locked or the member is away

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**Design note, 2026-12-16. Docs only: it changes no rule, no spec, no code and no fee.** PIPELINE item I, the D13 revisit. FAST lane (a note that changes no rule). Every recommendation below is a proposal; where it would change a spec, the change is named and left to that spec's own SAFE-lane review.

**The question.** Which safety actions must be able to run while the wallet is locked, or while the member's device is off, and how: pre-signed transactions held by the locked watcher or by a tower, key-less tower actions, a narrowly scoped hot key, or none. For each action: what can be pre-signed, what leaks if the stored data is read, what can be stolen or griefed, the fee choices (as questions only: the owner is setting the exit-fee policy), and what the designer does.

**What "D13" means here.** Two decisions carry that name. `local-api.md` D13 ("idle never locks") is replaced by the idle lock (`local-api.md` 4.10, B0-4 and B0-13): the lock does not fire while a deadline-bound action that the locked watcher cannot complete is pending. `storage-encryption.md` E-D13 is the locked watcher itself (8.7): a sealed bundle and penalty file, under a key KB kept only in the operating-system key store, that let a locked program watch and publish. The revisit asks whether that split is right for every safety action, and what B0-13b (pre-signed claim fee levels, owner question OD-39) can and cannot add.

**Fix round 1 (review rev278a, NACK on M1).** The note now separates three states:
- a wallet whose lock was evaluated with the event already known;
- one that was **already locked** when the event came, or that **started locked after a crash or reboot**;
- a device that is off.

IL-4's holds only stop the move to locked. They protect nothing once the wallet is locked. Two cases were uncovered, and each now has options and a recommendation:
- U1: a host breaches after the lock, in a fee spike (5, A1);
- U2: a restart with a released-payment claim pending (5, A4).

The Lows are fixed:
- the reason option (d) cannot end the hold;
- the burn citation;
- PS-T5's fee bound, and the stale fee coins;
- PS-T8 is now conditional;
- PS-T2 says how the fee floor is raised.

New decisions D-presign-9 and D-presign-10; D-presign-1, -2, -4 and -8 are amended.

**Marks.** As `spec/exit.md`: **[S]** read first-hand in a primary source for this note; **[S, via X]** a designer quote taken from document X, not re-read today; **[R]** reasoning, not checked by a source or a test.

## Contents

1. The answer in brief
2. What the designer says
3. The fixed constraints
4. The mechanisms
5. Action by action
6. Two states that are not the same: locked, and off
7. Fee questions for the owner's exit-fee policy
8. Decisions
9. Test plan

## 1. The answer in brief

"Locked, device on" below means **locked before the event, or started locked after a crash or reboot**. In that state IL-4's holds no longer apply: they decide only whether the lock fires (rev278a M1).

| Action | Pre-signable? | Locked, device on | Device off | Recommendation |
|---|---|---|---|---|
| A1. Penalty against a revoked host commitment (`to_local`, payment outputs, second stage) | Fully, at revocation (option C fixes the second-stage txids) | Locked watcher from `watch.gzp`. **A fee spike above `penalty_rate` is not covered** (U1) | Towers (state blobs); a spike is not covered | Keep as specified: penalty file plus at least one counting tower. For U1, the watcher wakes the person when its top rung is below the needed rate (D-presign-9). The fee itself is Q2's |
| A2. Response to an old tree or leaf state | Fully, once such states exist | Not needed in the first milestone | Not needed in the first milestone | Nothing now: one tree version per funding output. Kind 3 tower record with the timed layer |
| A3. End-date payouts (distribution transaction, payouts on the path, kickoff payout, spare payout) | Fully, at creation; never revoked | Locked watcher from the bundle, from E | Nobody, unless the member opted in to tower payout blobs | Keep the bundle. Offer tower payout publication as an opt-in at joining; the owner's question 3 decides the default |
| A4. On-chain claim of a released incoming payment by `go_on_chain_by(h)` | **No.** The claim needs the member's own commitment on chain, and that needs the key (W2, CN-11) | **Cannot. Exposed.** The idle lock waits (IL-4 H3 (a)), but a restart starts locked (U2) and a confirmed manual lock locks (IL-7) | Cannot. Exposed | Keep the lock-waits rule as the rule, not a stopgap. B0-13b's fee levels alone cannot end the hold. For U2: tell, wake, and count the claim inside the cap (D-presign-10). Bound the locked and off cases (D-presign-8) |
| A5. Exit steps before a deadline (tree path, commitment, claims) | Tree steps fully; the commitment no | Tree steps only; cannot finish | Cannot | Under design 2 no tree step needs to run locked by itself; the lock already waits for a started exit (H3 (b)), though a restart can still leave its key-bound step exposed (U2). Consider narrowing what the bundle carries |
| A6. Sweeps of the member's outputs | Needs the key | Not needed: no deadline | Not needed | None |
| A7. The host's dated duties (forcing by `host_spare_by`, spare sweep, its penalties) | Tree path and spare sweep yes; its commitment no | A host stays unlocked (IL-4 H2) | Its towers answer its penalties | Unchanged |

**No new hot key in the first milestone.** The one narrowly scoped key worth considering later is a **fee key** that controls only set-aside fee coins and signs live children for anchors (4.4). It addresses fee spikes and replacement cycling while locked. It does not help A4, whose blocker is the commitment, not the fee.

## 2. What the designer says

The designer's posts are the authority. Read first-hand for this note: Delving Bitcoin topic 1143 posts 1, 16 and 26, and topic 1242 post 1 (the first part verbatim; its later sections were not readable verbatim today).

- **Clients come online; nothing acts for them.** Design 1: "The timeout condition forces all clients to come online before the timeout and exit the mechanism" (1143/1 [S]); "software running on mobile phones can be made to come online via Android or iOS application notification mechanisms" (1143/1 [S]). The model is a person whose app is woken, not a watcher acting while the app is locked.
- **Design 2 moves the end-date duty to the host.** "we can instead have the signatories sign an `nLockTime`d transaction that sends the funds to the clients", and "the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation" (1143/26 [S]). This is why A3's payouts need no key.
- **Payments that run short go on chain.** "participants ***MUST*** drop the construction onchain" when a payment's remaining time is shorter than the exit's (1143/16 [S]). That is A4, and the designer gives no way to do it without the participant.
- **Old channel states.** Leaves hold ordinary Poon-Dryja channels: "Standard Poon-Dryja mechanisms then ensure that the LSP publishes its ***latest*** commitment transaction" (1242/1 [S]). Old tree states are outrun by shorter relative locks (1143/1 [S]) or, in the later design, made "punishable" by a poisoning transaction that "any client can trivially CPFP" (1242/1 [S]). A1 is therefore Lightning's own penalty, and A2 a matter for 1.0's receiving-room phase.
- **Fees are exogenous, through P2A.** The state transaction "has 0 fee, and has a P2A output for feebumping" (1143/16 [S]); the kickoff is "0-fee with a P2A output (i.e. exogenous fees)" (1242/1 [S]); "clients may not have onchain UTXOs with which to pay for unilateral exit" (1143/16 [S]). For the client's own commitment he suggests "multiple versions with various feerates" (1143/21 [S, via `docs/design-2026-12/DESIGN-2-BUILD.md` D2B-9]), which owner decision 3 does not adopt.
- **Towers.** None of the four posts mentions a watchtower. The only tower in the designer's writing is the host's: "watchtowers with uptime uncorrelated with their actual LN node" (1242/2 [S, via `spec/watchtower.md`]).

**So the designer's position is: the client wakes and acts; the host must act at the end date and pay.** Everything in this note about a locked watcher or a key-less tower acting for the member is Gazpacho's addition, made because the owner asked for a wallet that is safe while locked (E-D13) and for a key-less tower (owner, 2026-12-06). Each such addition is recorded as a DEVIATION or OPTIONS line in section 8.

## 3. The fixed constraints

Any option must keep these. None is reopened here.

1. **Invariant T** (`storage-encryption.md` 8.7.2): no transaction in any version of the bundle or penalty file ever written can move value away from its rightful owner. In particular, **no own commitment of the member, current or old, completed or not**, in any file outside the encrypted journal (`exit.md` W2, `channel.md` CN-11). Every commitment is later revoked, and an old copy of a file can outlive the program's control; publishing a revoked own commitment hands the channel to the host's penalty.
2. **The tower is key-less** (owner, 2026-12-06; `watchtower.md` 1). A member may run its own always-on keyed node, which is the wallet itself (`watchtower.md` 8). A third party never holds a member's key.
3. **One pre-signed fee rate per transaction** (owner decision 3, 2026-12-03, restated with register row 193). The penalty ladder is the open question Q2; until it is answered, every penalty has one rung at `penalty_rate` (`channel.md` 10.3a). The locked watcher's CPFP ladder was withdrawn (`exit.md` 5.6).
4. **The owner is setting the exit-fee policy.** This note sets no rate, no budget and no payer. Section 7 lists the choices as questions.
5. **Only `signer/` holds secrets and signs** (the signer boundary). A watcher that signs would need its own signer instance and its own key.
6. **Fixed bytes cannot defend against replacement cycling** (`exit.md` 5.4, CYC; D-cyclefix-4). A pre-signed child or rung is the same txid every block, so a dated claim protected only by pre-signed bytes counts inside `UNPROTECTED_MAX`.

## 4. The mechanisms

### 4.1 Pre-signed, held by the locked watcher

The bundle `watch.gzw` and the penalty file `watch.gzp`, sealed under subkeys of KB (`storage-encryption.md` 8.7). The watcher runs only while the device is on and the operating system has unsealed KB (after login on a desktop; at boot on a Linux server with a systemd credential).

- **Leaks to a reader with the folder and KB** (the person's account or key store): factories, funding outpoints, amounts, tree transactions, dates, the payout destination, the count of the host's revoked states (8.7.5). Without KB: sizes and times.
- **Theft:** none under T.
- **Griefing:** publishing the member's tree path early, which buries the upper levels and costs the siblings the cheap rotation and the whole-factory close (8.7.5). 8.7.5 also names spending set-aside fee coins (item B7). That is legacy: the pre-signed child ladder that used them was withdrawn (`exit.md` 5.6), so under design 2 the bundle holds no fee coin.
- **Fails when:** the device is off; the key store is missing (`no_key_store`); the penalty file is cut (detected, `penalty_file_short`).

### 4.2 Pre-signed, held by a tower

A tower holds state blobs, encrypted under the trigger's txid, and backup blobs it cannot read (`watchtower.md` 2). Proposed and off by default: plaintext payout blobs it publishes from E (`watchtower.md` 2.6).

- **Leaks:** before any breach, only timing, counts and sizes; after a breach, that state in full. A tower run by the host can decrypt every state blob before any breach and knows which members are covered (`watchtower.md` 9). Plaintext payout blobs reveal the path, amounts and payout script to the tower at upload.
- **Theft:** none. Every output pays the member's `payout_script` or the tree's own assignment.
- **Griefing:** none beyond failing to act. A tower cannot skip up a penalty ladder (BIP 68 locks), and cannot publish a payout before E (its lock time).
- **Fails when:** the tower is down, lost the blob, or its `retain_until` has passed. Liveness checks and two operators answer that (`watchtower.md` 6, 7).

### 4.3 Key-less tower actions

A key-less party can broadcast anything already complete and can add the keyless anchor-only child (`exit.md` 5.2: 65 bytes, its whole 240-sat input as fee). It cannot add a child that needs a coin, cannot climb, and cannot defend against cycling. This is all a tower or a locked watcher can do for fees.

### 4.4 A narrowly scoped hot key

Three candidates were considered.

| Key kept hot | What it would enable while locked | What a thief with it gets | Verdict |
|---|---|---|---|
| The channel key (to complete the own commitment, A4) | The commitment step, so the claim of a released payment | With the host's co-signature, the balance; a revoked state published at will. Same as an unlocked theft | **Rejected.** It is not narrow; it is the wallet |
| The payout-script key (to bump a payout or penalty from its own output, `exit.md` P1, 5.3) | A live child above R on payouts and penalties | Every on-chain output already paid to the member: after E, the whole balance | **Rejected.** Bitcoin script cannot limit where the key may send |
| **A fee key**: a separate hardened key that controls only coins the person set aside for fees, and signs live CPFP children on keyless P2A anchors | A live, climbing child on any tree step or payout from those coins; a fresh txid each block, so a defence against cycling while locked | The set-aside fee coins, and nothing else | **Worth specifying later** (D-presign-6). Not needed for the first milestone's gate |

The fee key changes no transaction's shape: its child spends the existing P2A anchor plus a fee coin, as `exit.md` 5.3's wallet child does. It is signed live, so it is not a second pre-signed rate under decision 3. It still cannot help A4 (the commitment needs the channel key) or bump a penalty (penalties carry no anchor, P2). It would add a key outside the unlock to `signer/`'s duties, a new item to `storage-encryption.md` 8.7.1's "Cannot sign anything", and a question for the owner's fee policy: whether a member pays above R while locked (7, FQ2).

### 4.5 None: the lock waits, or the person unlocks

The idle lock does not fire while a deadline-bound action that needs the key is pending, and a manual lock is refused until the Q11 notification exists (`local-api.md` 4.10 IL-4, IL-7). Its cost is a key kept in memory for as long as the action is pending. **It decides only whether the lock fires.** It protects an action known when the lock is evaluated, on a device that stays on and keeps running. It does nothing for an event that arrives after the wallet locked, for a wallet that started locked after a crash or reboot, or for a manual lock the person confirmed (IL-7, once Q11 exists).

### 4.6 The host acts

Under design 2 the host must force a silent member out before E and pay for it (1143/26 [S]; `exit.md` 4.4, H6). That is not a mechanism the member controls, but it is why most of the member's actions before E need nothing at all.

## 5. Action by action

### A1. Penalty against a revoked host commitment

- **Pre-signable:** fully. At each host revocation the member signs one ladder per output: `to_local` (target 0), each payment output (target 1, best effort) and each payment output's second stage (target 2, the guarantee), against the HTLC transactions' fixed txids (option C; `exit.md` O-1, CH-OP-2; `channel.md` 10.3). Each rung pays the member's `payout_script`, has no anchor, and takes its fee from the swept value.
- **Held by:** the penalty file (locked watcher) and every counting tower; above `UNPROTECTED_MAX` an update counts only once a counting copy acknowledges (CH-20).
- **Leaks:** see 4.1 and 4.2. After a breach the tower learns the channel; a host-run tower knows coverage beforehand.
- **Theft:** none. A penalty is valid only against a revoked state the host itself must publish first.
- **Griefing:** none in practice. Publishing needs the revoked state on chain. A holder cannot jump to the top rung (BIP 68 locks, CH-17); under the ladder profile (`channel.md` 10.3a, 2026-12-17) the top rung unlocks 118 blocks after the revoked commitment confirms on signet, and no rung pays more than half its output.
- **Fees:** (2026-12-17, FQ1 answered for penalties) the ladder profile: 10, 20, 50 and 200 sat/vB on the `to_local` and second-stage penalties, one rung at 10 on each payment-output penalty (`channel.md` 10.3a). A locked or absent member loses a large output only if the market stays above each rung until the next unlocks and then above 200 sat/vB for the last blocks of the window; outputs below 4,440 sat keep rung 0 alone, as before (`channel.md` 10.3a, "The plain risk"). IL-4 H3 (c) helps only when the revoked commitment is **already confirmed when the lock is evaluated**: the wallet then stays unlocked and can re-sign live (P1). **A breach after the lock (U1 below), or with the device off, is not covered.** FQ1.
- **The designer:** standard Poon-Dryja (1242/1 [S]); no tower.
- **Options:** (a) as specified, penalty file plus towers; (b) add a fee key (4.4): useless here, penalties have no anchor; (c) a pre-signed ladder (Q2 (a)), which helps the device-off case and needs the owner's exception to decision 3.
- **Recommendation:** (a), unchanged. The fee residual, whether the wallet is locked or off, is Q2's to settle, and this note only states it (D-presign-1).

#### U1. The host breaches after the member locked, in a fee spike

**The case** (rev278a M1). The member locks while no revoked state is on chain, so H3 (c) does not hold the lock. Later, while the market is above `penalty_rate`, the host publishes a revoked commitment.
- The watcher sends the one rung, which does not confirm.
- It cannot re-sign, cannot add a child (penalties carry no anchor, P2) and cannot unlock itself.
- If the spike lasts until `penalty_send_by`, the host's delayed path takes `to_local` and the HTLC transactions' outputs.

A rational host picks exactly this moment, so it is the main case, not a corner. The window is long: `penalty_send_by` = c + W − B − A − M, about two weeks in the first milestone (`exit.md` 4.4; `safety-rule.md` 7). So the spike must last most of two weeks, or the person must stay away that long.

**Options.**
- (a) **State the residual only**, as today.
- (b) **Wake the person.** When the watcher sees a confirmed revoked host commitment whose top held rung is below the needed rate, it raises an `at_risk` headline saying "unlock to answer at a higher fee", and the Q11 notification fires at once, not at `unlock_by − WAKE_LEAD`. With no fee estimate, it fails closed and treats the rung as below the rate. Once unlocked, the wallet re-signs live (P1) inside the window. This is `exit.md` 6.6's headline row "A revoked host state appeared…", made specific to a rung that is too low, with a wake.
- (c) **A pre-signed ladder** (Q2 (a)). Its upper rungs, BIP 68-locked, let the watcher climb alone. This needs the owner's exception to decision 3, so it is a fee matter on owner hold.
- (d) **Hold the idle lock while the market is above `penalty_rate`** on any channel that has revoked host states. It fails closed, but keeps keys in memory through every spike. It is still a lock rule, not a fee rule, though its trigger is a fee level, so it is put to the owner with FQ1.
- (e) **A fee key** (4.4). No use here: penalties carry no anchor.
- (f) **Towers.** The same as the watcher: one rung, no climb.

**Recommendation:** (b) now, as a proposal for `exit.md` 6.6 and `local-api.md` 4.7 and 4.10 IL-8. It needs no fee decision, and the two-week window makes a wake effective. (c) and (d) go to the owner with FQ1. The residual after (b) is a spike above `penalty_rate` lasting until `penalty_send_by` while the person does not respond: stated, and measured by PS-T1b (D-presign-9).

### A2. Response to an old tree or leaf state

- The first milestone has one tree version per funding output, no timed layer and no leaf advance (`exit.md` O-3, X-I7). No such state exists, so nothing is held (`watchtower.md` 2.3).
- From the timed layer or shared-leaf sales on, the response (burn, redistribution or the designer's poisoning transaction) is fully pre-signable, takes its fee from the value it spends, and goes in a tower's kind 3 record. Which response is `exit.md` open point 36's question.
- **The designer:** for an old state, the clients "can then retaliate by burning the `L` output to miner fees" (topic 1143 post 13 [S]); later, a poisoning transaction any client can CPFP (1242/1 [S]). The pre-signed "burn" transaction of 1143/16 [S] answers something else: the host withholding the fee bump of a 0-fee state transaction in order to claw back the original state (corrected in fix round 1, rev278a L2). A CPFP needs a coin or a fee key; a key-less tower cannot add one. That will matter when kind 3 is built.
- **Recommendation:** nothing now (D-presign-2).

### A3. End-date payouts

- **Pre-signable:** fully. The distribution transaction, every payout on the member's path (kickoff payout included, KP), the spare payout, and the leaf transaction are signed at creation, never revoked or superseded in the first milestone, each with its keyless anchor-only child. Lock time E, so nothing goes out before E.
- **Held by:** the bundle (`exit.md` 6.6: MUST hold them, written before `round_ack`); every counting tower as an encrypted payout backup it cannot read (`watchtower.md` 2.6); optionally, plaintext payout blobs a tower publishes from E (proposed, off by default; DESIGN-2-BUILD question 3).
- **Leaks:** the bundle as 4.1. Plaintext payout blobs: the path, amounts and payout script, to the tower, at upload, before any breach.
- **Theft:** none under T: from E the rightful owner of each shared output is the member set its payout names (`exit.md` 6.6).
- **Griefing:** payouts cannot be published before E. The leaf transaction in the bundle can: a thief with KB can put the member's path on chain early (4.1).
- **Fees:** up to R the host has paid inside the transaction; above R the anchor-only child gives about 1.34 sat/vB over a one-member payout (`exit.md` 5.2). A late host can replace a locked or coinless member's payout with its own commitment, which pays the balance rather than the capacity: the member loses nothing it was owed, only the host's lateness penalty is lost (`exit.md` 4.4, open point 49). FQ2, FQ4, FQ5.
- **What happens if nobody publishes:** the balance is not lost to the end date. The outputs stay spendable by the payouts, by further tree steps, by the host's current commitment (which pays the balance), and by any revoked host commitment, which only a penalty answers. So an absent member's risk after E is A1's watch interval, which ends only when a payout or current commitment spends the channel output (`exit.md` 4.4; `watchtower.md` 2.5).
- **The designer:** the LSP must exit and pay (1143/26 [S]); he does not say who publishes the clients' payouts.
- **Options:** (a) the bundle only (device on); (b) plus tower payout blobs as an opt-in, off by default (`watchtower.md` 2.6); (c) tower payout blobs on by default for members who use a counting tower.
- **Recommendation:** (a) plus (b), with the opt-in **offered at joining** with its privacy cost in plain words, because for a device that is off at E (a phone, a lost laptop) the tower is the only party that can close the revoked-state window early (D-presign-3). (c) is the owner's call under question 3.

### A4. On-chain claim of a released incoming payment

This is the action the D13 revisit is really about.

- **The duty.** Once the member has released a payment's secret, if the host has not removed the payment by `go_on_chain_by(h)`, the member must put its commitment on chain and claim the payment output before h; otherwise the host's timeout path takes it (`exit.md` 4.4, 7.6 P-1; 1143/16 [S]).
- **Pre-signable: no.** The claim spends an output of the member's **own** commitment. That commitment is completed only at broadcast, with the member's key, and a completed one must never leave the encrypted journal (W2, CN-11, invariant T). The member's half of the HTLC-success transaction can be signed in advance, but it is useless to a party that cannot publish the commitment it spends. The tree path above the commitment can be published while locked; the commitment cannot.
- **One partial exception [R].** If the **host** publishes its own current commitment, the member's claim on that commitment is a spend by the member alone with the secret, against a txid known when the commitment was signed. The member could pre-sign it at each update for every host commitment that carries a released payment, and hold it in the bundle. Under T it is harmless: it is valid only if that host commitment confirms, and pays the member. Its witness carries the payment's secret, which the host and the route already know.

The host never holds a completed member commitment. So its only way to take a released payment before E is to publish **its own** commitment, which is the one (d) spends (rev278a). **The reason (d) still cannot end the hold is the race, not the route** (corrected in fix round 1, rev278a L1):
- Before h, a confirmed host commitment meets (d)'s claim with nothing to race it.
- From h, the host's HTLC-timeout is valid too. The member's claim is fixed bytes at one rate. The host's timeout transaction is zero-fee with a 330-sat anchor keyed to the host (`channel.md` 5; CH-25), so the host outbids the claim with a child and can cycle it (constraint 6).
- A host that publishes its commitment shortly before h, or after it, wins at the cost of a child.

(d) therefore protects against a careless host, not a patient one.
- **Leaks:** that partial claim would put the payment hash, secret and amount in the bundle (B10 today holds heights only, deliberately).
- **Theft and griefing:** none from the partial claim. The real exposure is the missed claim itself: the payment's amount.
- **Fees:** the claim pays from the payment output or an anchor child (CH-6, CH-25); a dated claim must climb against cycling, which fixed bytes cannot do (constraint 6). FQ3.
- **Options:**
  - (a) **The lock waits** until the outcome is settled (IL-4 H3 (a)), as specified;
  - (b) B0-13b's pre-signed claim fee levels (OD-39);
  - (c) put the current own commitment in the bundle, with KB rotated at every rewrite and the old KB destroyed (the precondition 8.7.2 names before T may be broken);
  - (d) the partial exception above, as an addition to (a);
  - (e) the member's own always-on keyed node (`watchtower.md` 8), which is (a) on a machine that never sleeps.
- **Analysis.**
  - (b) **cannot end the hold by itself** [R]. A fee level on a claim does not make the claim publishable while the commitment needs the key. `local-api.md` 4.10's sentence "pre-signed claim fee levels would let (a) end for a claim whose highest level meets the needed rate" holds only if the commitment problem is solved first. This is recorded as CRITICAL (D-presign-4), so that B0-13b is not built on that premise.
  - (c) breaks T for every copy of the folder ever made, and its safety would rest on the key store forgetting old KBs (a key-store backup defeats it). Rejected.
  - (d) is cheap and safe, but it never removes the hold. The host chooses when to publish, and from h its fee-bumped timeout outruns a fixed-rate claim.
- **The designer:** the participant must go on chain (1143/16 [S]); no proxy.
- **Recommendation:** (a) as the permanent rule, not as a stopgap, with (e) offered to people who want to be away with payments pending. Re-scope B0-13b to the fee side of claims made **while unlocked**, or drop it, when OD-39 is answered. (d) is optional and low value (D-presign-4).

#### U2. The wallet starts locked with a released-payment claim pending

**The case** (rev278a M1). A crash, an operating-system update reboot or a power cut restarts Gazpacho, and a restarted Gazpacho always starts locked (`storage-encryption.md` 8.1; `exit.md` 6.6's headline "Gazpacho stays locked after a restart"). Once Q11 exists, a manual lock confirmed a second time (IL-7) ends in the same state. If B10 lists a released, unremoved payment, nothing can claim it until the person unlocks. A host that withholds the removal takes the payment after h. The hold H3 (a) was never consulted.

**What exists today.** `local-api.md` 4.10 IL-8 already names the case:
- the locked headline names the deadline (`payment_secret_released`);
- a terminal and log line is written from `unlock_by − WAKE_LEAD`, and is never called a reminder;
- the Q11 notification follows once its sender is built.

**Options.**
- (a) **Tell and wake.** The headline, and the Q11 notification from boot and again from `unlock_by − WAKE_LEAD`, for a wallet that starts locked with B10 entries. The person must unlock before `go_on_chain_by(h)`.
- (b) **Unattended unlock at boot** (`storage-encryption.md` 8.6 item 8: `--passphrase-fd` from a service manager's protected store; hosts only today, open point 10). Extended to members, it keeps the whole wallet key on the machine at boot. That is the always-on keyed node (A4 (e)) by another name.
- (c) **Unlock at boot only while B10 has a pending claim.** The passphrase or a key-file wrap would have to be sealed under KB for that window. A thief with KB in the window then gets the whole wallet, so it breaks the bound of 8.7.5. Rejected.
- (d) **Count every released claim inside `UNPROTECTED_MAX`**, so a restart can cost at most the cap. That is D-presign-8 (a).
- (e) **Pre-signed claims against the host's commitments** (A4 (d)). They cover a careless host only.

**Recommendation:**
- (a), as the spec already intends. The Q11 notification must fire at boot as well as at `unlock_by − WAKE_LEAD`, since a reboot can happen close to h. That is a proposal for `local-api.md` IL-8.
- (b) only as the person's explicit opt-in for an always-on machine, with the same words as A4 (e).
- (d) is the bound, with D-presign-8 for the owner.
- (c) is rejected.

The residual after (a) is a person who does not unlock before `go_on_chain_by(h)`: up to the payment, and inside the cap if (d) is chosen. PS-T8b measures it (D-presign-10).

### A5. Exit steps before a deadline

- **Pre-signable:** every tree step (fixed at creation, B4) with its anchor-only child; not the commitment; claims as A4.
- **Under design 2, no tree step needs to run locked on its own.** The only reasons to leave alone before E are a payment claim, a host fault, an unfinished round and the person's wish (`exit.md` 6.1). Each needs the commitment, so the key, or is detected only by the unlocked node. `leave_by_locked` is INTERIM, and INTERIM factories hold no balance. An exit started while unlocked keeps the lock waiting until its key-bound step is settled (IL-4 H3 (b)).
- **The leaf transaction and upper tree steps in the bundle** therefore serve only to resume an exit the unlocked wallet started, after a crash or restart that left the wallet locked. Their cost is the main griefing vector of 8.7.5 (early path publication by a KB thief).
- **Options:** (a) as specified: the whole path in the bundle from creation; (b) under design 2, put tree steps in the bundle only from `exit_started`, keeping the payouts from creation.
- **Recommendation:** (b), as a proposal for `exit.md` 6.6 and `storage-encryption.md` 8.7.2's own review: the same safety under design 2, and the KB thief's griefing is gone until an exit starts [R]. It needs one check first: that the kickoff-payout walk (6.4) never needs a tree step from the bundle. 6.6 already says the leaf transaction is kept "only for leaving alone before E" (D-presign-5).
- **Fees:** the anchor-only child only; above it, the person unlocks (5.6 withdrawn). FQ2.

### A6. Sweeps

No deadline (`exit.md` 6.3 step 7, 6.4 step 5). They need the payout-script key, and nothing is lost by waiting for an unlock. No mechanism is needed.

### A7. The host's dated duties

A host is a party with funds at stake and dates of its own: forcing a silent member from `host_spare_by`, the spare sweep, its own penalties. The idle lock already waits for them (IL-4 H2), so a host stays unlocked for the life of its factories. Its penalties can go to towers (`watchtower.md` 7.3). Its forced exit is a dated path that must climb against cycling, which a pre-signed form cannot do (constraint 6). No change (D-presign-7).

## 6. Three states that are not the same

The specs handle carefully a wallet whose lock was **evaluated** with the event already known: IL-4's holds keep it unlocked. They protect nothing once the wallet is locked (rev278a M1). So there are three states:
- **Locked, hold evaluated:** the event was known when the lock was due.
- **Already locked, or restarted:** the event came after the lock, or the wallet started locked after a crash or reboot, or the person confirmed a manual lock (IL-7, once Q11 exists). The device is on and the watcher runs.
- **Off:** the device is shut down, asleep or lost, or it is a phone whose background work is refused. Only towers act.

| Action | Locked, hold evaluated | Already locked, or restarted | Device off |
|---|---|---|---|
| A1 penalty | Watcher; IL-4 H3 (c) keeps the wallet unlocked if a confirmed breach's top rung is below the needed rate | Watcher, one rung; **a fee spike above `penalty_rate` is not covered** (U1); the wake of D-presign-9 is proposed | Towers, one rung; a spike is not covered |
| A3 payouts | Watcher from E | Watcher from E | Nobody, without opt-in payout blobs; the balance waits, exposed to A1's watch interval |
| A4 claim | Hold H3 (a): never locked while pending | **Exposed** until the person unlocks (U2) | **Exposed** |
| A5 started exit | Hold H3 (b) | **Exposed** for its key-bound step and claims (as U2) | Exposed for its claims |

**A4 when the wallet is locked or off after a release** is the gap the idle lock cannot close. A hold stops a timer, not a shutdown, a crash, a reboot, a laptop lid or a confirmed manual lock.
- `exit.md` (D-cyclefix-4) counts every coinless or **locked** member's dated claim inside `UNPROTECTED_MAX`. It does not say whether "locked" means locked when the payment is accepted or at any time before h.
- A coin-holding member whose wallet is unlocked when it releases a secret, and is then restarted locked or switched off, may be in neither class. Its claim is protected up to about 390,000 sat only while the unlocked wallet runs (`exit.md` 5.4).

Whether such a claim must count inside the cap, and how the wallet would know in advance, is open (D-presign-8). The safe reading is that every released claim counts inside `UNPROTECTED_MAX` unless the person runs an always-on node. That reading would shrink what a coin-holding laptop member can receive while it may be closed or restarted. The trade-off is the owner's.

## 7. Fee questions for the owner's exit-fee policy

Questions only. This note sets no fee rule.

- **FQ1.** Penalties while the wallet is locked (U1) or the device is off: is one rung at `penalty_rate` the policy (`channel.md` 10.3a), or does Q2 grant a ladder (an exception to decision 3)? Who sets `penalty_rate`, and is 10 sat/vB the default? Should the idle lock wait while the market is above `penalty_rate` (U1 (d))? **Answered for the ladder, 2026-12-17:** the owner grants fee levels on penalties only, in the small form (`channel.md` 10.3a: 10, 20, 50, 200 sat/vB; one level on the payment-output penalty; rung 0 stays 10 sat/vB, fixed by the profile, not a per-channel choice). The idle-lock question (U1 (d)) and the wake (D-presign-9 (b)) stay open.
- **FQ2.** Above R while the member is locked or off, on payouts and tree steps: does anyone bump for the member? The candidates are nobody (today: the anchor-only child), a tower-funded bump (open point 49), the member's own fee key (4.4), or the person after unlocking.
- **FQ3.** Claims of released payments (A4): if B0-13b goes ahead, are claim fee levels an exception to decision 3 (OD-39), and from what source: the payment output, or a reserved coin?
- **FQ4.** Would a single pre-signed own-output child on a payout, at one fixed rate, count as a second pre-signed rate for the same output under decision 3?
- **FQ5.** A tower that publishes payout blobs from E sends only the 240-sat anchor-only child. Is that the intended limit, or should the policy name a party who pays above it?
- **FQ6.** Does the exit-fee policy set a floor on what the member pre-signs (R, the lobby term, default 0.1 sat/vB), and does that floor reach penalties and claims as well as tree transactions and payouts?

## 8. Decisions

Each in the tagged form, with this job's IDs.

- **D-presign-1** `[OPTIONS] Penalties while the wallet is locked or the device is off (amended in fix round 1) — designer: standard Poon-Dryja penalties, no towers (1242/1) — options: (a) penalty file plus towers, one rung at penalty_rate; (b) a fee key (no use: penalties carry no anchor); (c) a pre-signed ladder (Q2 (a)) — choice: (a) unchanged; the fee-spike residual, locked (U1, D-presign-9) or off, is stated and left to Q2, since it is a fee question — revisit when the owner answers Q2 or sets the exit-fee policy.`
- **D-presign-2** `[UNCLEAR] Old tree and leaf state responses — designer: burn the L output on an old state (1143/13; corrected in fix round 1, 1143/16's burn answers a withheld fee bump), poisoning that any client can CPFP (1242/1) — options: burn, redistribute, poison; tower kind 3 — choice: nothing in 1.0.0 (no such states exist); flag that the designer's response expects a CPFP, which a key-less tower cannot add — revisit with the timed layer and exit.md open point 36.`
- **D-presign-3** `[OPTIONS] Who publishes the payouts at E when the device is off — designer: the LSP must exit and pay (1143/26); silent on who publishes the clients' payouts — options: (a) bundle only; (b) plus tower payout blobs as an opt-in, off by default; (c) on by default with a counting tower — choice: (a) + (b), the opt-in offered at joining with its privacy cost stated, because only a tower closes the revoked-state window for a device that is gone — revisit when the owner answers DESIGN-2-BUILD question 3.`
- **D-presign-4** `[CRITICAL] A released payment's claim cannot be pre-signed into a locked watcher — designer: participants MUST drop the construction on chain (1143/16) — position: the claim spends the member's own commitment, which needs the key and must never leave the journal (W2, CN-11, invariant T); local-api.md 4.10's note that B0-13b's levels "would let (a) end" holds only if that is solved — options: (a) the lock waits (as specified); (b) B0-13b's fee levels; (c) the own commitment in the bundle with KB rotation (breaks T); (d) pre-signed claims against the host's current commitments, as an addition; (e) the person's own always-on keyed node — choice: (a) permanent, (e) offered, (c) rejected, (d) optional, because from h the host's fee-bumped HTLC-timeout outruns a fixed-rate claim (reason corrected in fix round 1); B0-13b re-scoped to claims made while unlocked, or dropped, when OD-39 is answered — revisit if a channel construction lets a key-less party publish the member's latest state safely.`
- **D-presign-5** `[OPTIONS] What the bundle carries before an exit starts, under design 2 — designer: silent (no locked watcher) — options: (a) the whole tree path from creation (exit.md 6.6, storage 8.7.2 B4); (b) payouts from creation, tree steps only from exit_started — choice: propose (b) to those specs' SAFE review: no design-2 action needs a tree step while locked, and (b) removes a KB thief's early path publication until an exit starts — revisit if the review finds a locked path that needs a tree step (first check the kickoff-payout walk of 6.4).`
- **D-presign-6** `[DEVIATION] A fee key: a hot key that controls only set-aside fee coins — designer: exogenous fees through P2A, clients may hold no coins (1143/16); owner: towers key-less, no third party holds keys — options: no hot key; the fee key, held by the person's own watcher under KB; the channel or payout-script key (rejected: not narrow) — choice: none in 1.0.0; specify the fee key later as an opt-in if FQ2 says the member pays above R while locked; it changes no transaction shape and is signed live, so it is not a second pre-signed rate, and it is the only locked-wallet defence against cycling — revisit with FQ2, open point 49, or if cycling losses inside UNPROTECTED_MAX prove material.`
- **D-presign-7** `[OPTIONS] The host's dated duties while locked — designer: the LSP must act and pay (1143/26) — options: pre-sign the host's forced path for a host watcher; the lock waits (IL-4 H2) — choice: the lock waits, unchanged: the forced path is a dated path that must climb against cycling, which fixed bytes cannot do — revisit if hosts ask to lock between duties.`
- **D-presign-8** `[UNCLEAR] A released claim on a wallet that is then locked, restarted or switched off (widened in fix round 1) — designer: the client must come online (1143/1) — position: D-cyclefix-4 counts coinless and locked members' claims inside UNPROTECTED_MAX; a coin-holder whose wallet restarts locked or goes off after a release may be in neither class, and the idle-lock hold cannot stop a restart, a shutdown or a confirmed manual lock — options: (a) count every released claim inside UNPROTECTED_MAX unless the person runs an always-on node; (b) count only locked and coinless claims, as now, and warn; (c) count by device kind (a laptop or phone inside the cap, a server outside) — choice: none here; the safest is (a), which costs receiving room for laptop members; left to the claims-cap work and the owner — revisit when the cap is built (trust audit F-1).`
- **D-presign-9** `[OPTIONS] U1, a breach after the lock in a fee spike above penalty_rate (fix round 1, rev278a M1) — designer: standard Poon-Dryja, the client comes online (1143/1, 1242/1) — options: (a) state the residual; (b) the watcher wakes the person (at_risk headline and the Q11 notification at once) when a confirmed breach's top held rung is below the needed rate, failing closed without an estimate; (c) a pre-signed ladder (Q2, owner hold); (d) the idle lock waits while the market is above penalty_rate (owner, with FQ1); (e) a fee key (no use, no anchor) — choice: (b), proposed to exit.md 6.6 and local-api.md 4.7 and 4.10, because the window of about two weeks makes a wake effective and it needs no fee decision; (c) and (d) to the owner — revisit when Q2 is answered or if PS-T1b's residual is judged too large.`
- **D-presign-10** `[OPTIONS] U2, a wallet that starts locked after a crash or reboot (or a confirmed manual lock) with a released-payment claim pending (fix round 1, rev278a M1) — designer: the participant must go on chain (1143/16) — options: (a) tell and wake: the headline, and the Q11 notification from boot and from unlock_by − WAKE_LEAD; (b) unattended unlock at boot as an explicit opt-in (storage 8.6 item 8, hosts only today); (c) unlock at boot only while B10 is non-empty (rejected: a KB thief then gets the wallet); (d) count released claims inside UNPROTECTED_MAX (D-presign-8 (a)); (e) pre-signed claims against host commitments (a careless host only) — choice: (a), with the wake at boot proposed for local-api.md IL-8, (b) as an opt-in for always-on machines, (d) as the bound for the owner — revisit when Q11 lands or the claims cap is built.`

## 9. Test plan

Each test asserts an outcome (amounts to the satoshi, txids, who can spend), not only that a rule fired. Existing tests are cited where they already cover a row; the new ones are named PS-T1 to PS-T9. Regtest unless marked.

| Test | Covers | Setup | Asserts |
|---|---|---|---|
| PS-T1 | A1, locked | The member locks with the device on; the host publishes a revoked commitment with two payment outputs | The watcher alone confirms the `to_local` penalty and both payment-output penalties from `watch.gzp`; the `payout_script` receives each swept amount less that rung's fee; no unlock happened (WT-T1 is the tower's version) |
| PS-T1b | A1, U1 | The member locks while no revoked state is on chain. Then the floor of PS-T2 is raised, and the host publishes a revoked commitment | The idle lock had fired (no hold applied). The watcher sends the one rung and nothing else. Under D-presign-9 (b), if built, the `at_risk` headline and the wake fire at the breach's first block. With nobody unlocking, the host's delayed path takes `to_local` at c + W; the loss is asserted to the satoshi. Variant: the person unlocks inside the window, the floor stays, and a live re-signed rung above the floor confirms paying the `payout_script` the swept value less its fee |
| PS-T2 | A1, off | The device is stopped; one tower only | As PS-T1, by the tower. Then a second run with the fee floor above `penalty_rate` for the whole window: the regtest mining node runs with `-blockmintxfee` set just above `penalty_rate` (for 10 sat/vB, 0.00011 BTC/kvB), so blocks mined with `generatetoaddress` leave the rung in the mempool. The penalty does not confirm, and the host's delayed path takes `to_local`. The loss is asserted to the satoshi, so a change to the residual is seen |
| PS-T3 | A3, locked | Locked from before E; the host absent | From E the watcher publishes the distribution transaction (or the walk's payouts) with anchor-only children; each payout script receives its amount; nothing is published before E |
| PS-T4 | A3, off, opt-in | Device stopped before E; payout blobs given to a tower | The tower broadcasts nothing before E, the payouts from E, and stops when the spends are buried; amounts asserted. Without the opt-in: nothing is published, and the channel output stays unspent |
| PS-T5 | T, all | A copy of the folder plus KB, in a harness that tries to broadcast every transaction in every version of `watch.gzw` and `watch.gzp` at every height from creation to past E | No confirmed transaction pays any output to a party other than the tree's own assignment, the member's scripts or miners. The total fee paid equals the confirmed signed transactions' own fees (the host's prepaid fees in tree transactions and payouts, the penalties' fees from the swept value) plus 240 sat per confirmed anchor-only child. No wallet coin is spent (fixed in fix round 1, rev278a L3: the bundle holds no fee coin under design 2). Simulator first, then regtest |
| PS-T6 | A4, the rule | A released payment, the host withholds its removal | The idle lock never fires before the outcome (R-B0-5 asserts this); then the claim confirms and the member receives the amount |
| PS-T7 | A4, (d) | As PS-T6, but the member is let lock while the host publishes its own current commitment, confirmed before h | The pre-signed claim on the host's commitment confirms before h and the member receives the amount; the host's timeout spend is refused. Only if (d) is built |
| PS-T7b | A4, (d), why it is low value | As PS-T7, but the host's commitment confirms at h, and the host sends its HTLC-timeout with a child on its own 330-sat anchor above the claim's fixed rate | The host's timeout spend confirms, and the member loses exactly the payment's amount. This records that (d) does not protect against a patient host (rev278a L1). Only if (d) is built |
| PS-T8 | A4, off | A released payment, then the device is stopped until after h; the host withholds the removal and goes on chain | The amount lost equals the payment, to the satoshi. Today's cap accounting is asserted **as it is** (whatever it counts for this claim), so a change is seen. **Conditional:** only if the owner chooses D-presign-8 (a), add the assertion that the claim was counted inside `UNPROTECTED_MAX` when it was accepted. Until then that assertion is not part of any gate (fixed in fix round 1, rev278a L4) |
| PS-T8b | A4, U2 | As PS-T8, but the program is killed and restarted, so it starts locked, instead of stopped. Variant: once Q11 exists, a manual lock confirmed a second time | The watcher runs and the locked headline names the deadline (`payment_secret_released`). Under D-presign-10 (a), if built, the wake fires at boot and again at `unlock_by − WAKE_LEAD`. (i) With nobody unlocking, the loss equals the payment, to the satoshi. (ii) Unlocked before `go_on_chain_by(h)`, the claim confirms and the member receives the payment amount |
| PS-T9 | W2 | Simulator: every file the watcher, a tower or a folder copy can read, after many updates | No transaction in them spends the channel output with the member's signature, current or old (SIM-CH-23 covers the journal side) |

Vectors are not affected: this note adds no format.
