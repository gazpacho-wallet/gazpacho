# Upstream SuperScalar against Gazpacho: the comparison

Study note, 2026-12-23 (job upcmp). **SAFE lane, docs only.** This note imports no upstream code and changes none of ours. It adds one work item to `docs/MILESTONE-PLAN.md` (M4).

**Why it exists.** The owner, 2026-12-23 (D-chat-29, [CRITICAL]): "make sure we compare the two, we may do things that innovate on it and we may get things wrong so we need assessments before any code crosses that gap." Until this note is reviewed, no upstream code is imported, and none of ours is changed to match upstream.

**Source authority** (`SOURCES.md` 1). The designer's posts come first: Delving topics 1143 and 1242, cited as our documents cite them (for example 1143/26, 1242/1). The upstream repository is an incomplete implementation. It is evidence, not authority. Where upstream and the designer disagree, this note says which side is closer to the designer and follows the designer.

**What was read, and how.**

- Upstream (`github.com/8144225309/SuperScalar`) was cloned read-only into an empty directory on 2026-12-23. It was read as data only: none of its scripts, builds or code was run, and nothing was posted there.
- Upstream's open pull requests were read with `gh pr view`.
- Gazpacho was read at `main` `87e131e0`.
- Every row cites a file and line. Rows marked "branch" cite an unmerged upstream branch, never its `main`.

## 0. In one screen

- **Upstream's default branch has not moved since our import.** `main` is still `50f7fa13` (the merge of upstream #505, 2026-11-13), the commit `core/superscalar/IMPORT.md` pins. `git log 50f7fa13..origin/main` is empty. All 38 imported files have the same SHA-256 on both sides. So comparisons (a) "against the commit we imported" and (b) "against upstream today" are the same comparison. Section 1 has no row, by measurement.
- **The real differences are in code we never imported.** Gazpacho imported only the tree builder and the signing primitives. Everything else is our own: the channel engine, exits, the claim paths, the tower, the journal, the signing round and the payouts. Upstream wrote its own versions of all of these: `channel.c`, `client.c`, `lsp.c`, `sweeper.c`, `watchtower.c`, `persist*.c`, `lsp_rotation.c`, and #508's `factory_payout.c` on a branch. Section 2 compares them area by area.
- **Counts over 54 rows:**

  | Class | Meaning | Rows |
  |---|---|---|
  | (i) | We differ on purpose | 17 |
  | (ii) | Upstream has a protection we lack | 7, two of them already known and owed (X-1, X-7) |
  | (iii) | We hardened something upstream still lacks | 22 |
  | (iv) | Both differ from the designer | 3 |
  | (v) | Unclear | 5 |

- **No class (ii) row can lose member money today.** Every member balance is held at zero by switch S-A, `cc->design2 = 0`, the stop-date stand-in and `UNPROTECTED_MAX` (`docs/MILESTONE-PLAN.md` 2).
- **One class (ii) row is a safety defect for the day balances unlock** (X-2). Nothing in our code reclaims a member's own timed-out outgoing payment on chain. `spec/exit.md` P-1 step 5 says it is reclaimed. The defect is not on the balance gate's list. This is why the work item goes in M4, before balances unlock in test builds (section 5).
- **Recommended next step:** make X-2 a failing test now, add it to the gate list beside SL2-D3b, and build the spend in B9d's scope.

## 1. What changed upstream since our import

**On the default branch: nothing.**

- `main` is `50f7fa13`, committed 2026-11-13, the pinned commit.
- Every pull request merged upstream (#484 to #510, the last merges on 2026-11-14 UTC) is an ancestor of the pin. The pin is the last of them, #505.
- `core/superscalar/IMPORT.md` already records the changes between our first import (`e6573950`) and the pin, for the files we take: #476, #486, #487, #488, #494, #495, #504, #505.

| Upstream change merged since `50f7fa13` | What it does | Why | Commit |
|---|---|---|---|
| none | — | — | — |

**Open upstream pull requests that touch the eight areas.** These are not merged, so they are not changes upstream; they are listed so that the next reader knows what to watch. None was imported, and none may be (owner, 2026-12-10: never import or copy from #508 or #512).

| PR | Branch head, last updated | What it does (from its description) | Areas | Where this note uses it |
|---|---|---|---|---|
| #508 | `6e79b537`, 2026-11-14 | End-date payouts on every shared output, no LSP-alone path at the end date, a co-signed LSP commitment, and the LSP's forced exit before T0 | tree, end-date payout, exits | P-1 to P-8. Our oracle (`tests/oracle/`) is pinned to this same head, so there is nothing new to compare |
| #512 | `fd93f1a2`, 2026-11-13 | Channel-update engine slice 2b-1 (based on #508): commitment 0 both ways, exit lock, penalties at several fee rates | penalties, claims | W-2 |
| #511 | `80698343`, 2026-11-13 | Members create and keep their own preimages; the LSP sees only the hash | claims | X-3 |
| #503 | `da7cb118`, 2026-11-14 | Members prove their key on join and reconnect, bound to the Noise session | safety checks | N-7 |
| `fix/rotation-keys-1..4`, `fix/rotation-crash`, `fix/rotation-resume` (branches, no open PR found) | 2026-11-02 to 11-05 | Per-factory keys at rotation; no double claim through a released key; validate before the irreversible close | rotation | R-2, R-3 |

## 2. The difference table

**Columns.** Each row gives:

- **Upstream:** what upstream does, cited at `50f7fa13` unless a branch is named.
- **Ours:** what we do, at `87e131e0`.
- **Class:**
  - (i) we differ on purpose;
  - (ii) upstream has a fix or protection we lack, a possible defect of ours;
  - (iii) we fixed or hardened something upstream still has: **never import it back**;
  - (iv) both differ from the designer's posts;
  - (v) unclear.
- **Recommendation:**
  - **keep** ours;
  - **adopt** upstream's idea, by writing our own code and tests;
  - **owner**, an [OPTIONS] decision in section 6;
  - **ask the designer**, a local draft question in section 7 that is not posted.

**Nothing is adopted in this pull request.**

### 2.1 Tree shape and builder

| # | Upstream | Ours | Class | Rec. |
|---|---|---|---|---|
| T-1 | Default shape: advanceless, fan-out of at least 4 a level, one member per pseudo-Spilman leaf (#494; `CHANGELOG.md`; INV-38) | The shape comes from the terms: interior widths, then binary splits (`core/tree/shape.c:30-47`). The solo tree puts the channel on the last tree transaction, with no leaf kickoff and no spare (`core/tree/model.c:194`; `SOLO-TREE.md`) | (i) `SOLO-TREE.md`; IMPORT.md's #494 row | keep |
| T-2 | One member per leaf and no Decker-Wattenhofer layer, in both implementations | Same | (iv). The designer's leaves hold several clients ("pointless" with one, 1242/1) and his interior is DW. Both implementations are equally far from it; ours records it (row 116; owner decision 9) | ask the designer (Q-upcmp-1) |
| T-3 | #486: a level wider than its member count is refused; at most 8 layers | `tr_children` refuses `m <= a` (`core/tree/shape.c:39`); `GZ_TREE_MAX_LEVELS` 8 (`core/tree/include/gazpacho/tree.h:41`); `tests/scale/tree_shapes.c` "defects" | same (counted under (i): our own checks kept on purpose, IMPORT.md) | keep |
| T-4 | One builder; `factory_check_tree_fees` audits each built transaction | Two builds of one tree compared byte for byte (`core/tree/checks.c:270-347`). The import's audit is also called, and a failure is a refusal (`tree_import.c:167-169`). The D2 check reads nSequence 1 from the signed bytes and requires every spent script to be its signers' BIP 86 key (`core/tree/checks.c:418-487`) | (iii) | keep |
| T-5 | Rate 0 allowed, with a zero-value anchor (#476) | Rate 0 refused. Term 32 has a floor of 100 sat/kvB (`spec/terms.md` 4.2; `core/tree/payout.c:245`), and the anchor is always 240 sat | (i) row 122; owner decision 6: the anchor is a coinless member's only fee lever | keep |
| T-6 | `factory_compute_ewt_for_shape` can write past a 16-entry array for a level wider than 16 (IMPORT.md, "Upstream defects") | Called only from `tests/scale/tree_shapes.c`, which refuses widths above 16 | (iii) | keep; the vendored file stays unedited |

### 2.2 Nonces and signing rounds

| # | Upstream | Ours | Class | Rec. |
|---|---|---|---|---|
| N-1 | `musig_generate_nonce`: a session id from `/dev/urandom` and nothing else; no message, no extra input (`src/musig.c:9-15, 463-480`) | `secp256k1_musig_nonce_gen` with port randomness, the incarnation and a counter, plus the digest, the key-aggregation cache and an extra input over (round, tier, index) (`core/signing/signing.c:1293-1306`; `signer/round.c:561-577`) | (iii) | keep |
| N-2 | Nonces are relayed by the LSP as unsigned JSON. A client puts whatever came back into its own slot, its own nonce included (`src/client.c:3200-3206`) | Each nonce is signed by its contribution key over (round, tier, index, nonce) (`core/signing/signing.c:1318-1319`). The signer refuses unless its own nonce comes back unchanged (`signer/round.c:663`) | (iii) | keep |
| N-3 | Individual partial signatures are not verified. Only the aggregate is checked (`src/lsp.c:1271-1290`). On failure: up to 3 retries with fresh nonces, and nobody is blamed. Upstream's own INV-17 ("a failure names the signer") is not met | The host checks each partial on arrival, blames its sender (`core/signing/signing.c:2505-2520`), and verifies each final from its bytes (`:2363`) | (iii) | keep |
| N-4 | The musig session counts a repeated partial twice, so "all collected" can be true with a slot empty (`src/musig.c:307-321`; #508 repeats it) | Slots are tracked and duplicates refused (`core/signing/signing.c:1267, 2506-2509`) | (iii). Upstream's failure is liveness only | keep |
| N-5 | The LSP sends its tree partials first, with the nonces (`src/lsp.c:1131-1150`) | The host signs last, only after every member partial is in and commitment 0 is stored (`core/signing/signing.c:2407, 2521`; `spec/signing-round.md` 5, 14.2) | (i) `spec/signing-round.md` 17 points 7 and 8 | keep |
| N-6 | A retry signs the same tree again with fresh nonces (upstream `docs/p6-bounded-nonce-retry.md`). INV-16: a retransmission uses a new nonce pair | Never a second nonce per (round, item) (S2). A new attempt after any released partial needs a new funding outpoint (H11). Saved bytes are resent (S3) (`spec/signing-round.md` 11) | (i). Both are safe | keep |
| N-7 | Noise NK: the client is not authenticated to the LSP. #503 (branch) adds a challenge bound to the session | BOLT 8 with the member's static key (`spec/transport.md`), and every round message signed (N-2) | (iii) against upstream `main` | keep |
| N-8 | Abort is an unsigned `goto fail_pre`. Some early-fail paths leave a secret nonce unwiped (`src/lsp.c:1123-1129`; `src/client.c:3071-3083`) | A signed `round_abort` with reasons. The secret nonce is wiped on abort and on every signer exit (`core/signing/signing.c:692`; `signer/round.c:651-655, 697`) | (iii) | keep |
| N-9 | — | Our own gap, not an upstream protection: the signer port puts incarnation 0 into `session_id32` "until piece A4" (`signer/round.c:561-566`), where `spec/signing-round.md` 8 asks for the saved start count. Fresh randomness and S1/S2 still prevent reuse | (v) | keep; tracked by piece A4 |

### 2.3 The end-date payout (upstream #508, branch `fix/end-date-payout` at `6e79b537`)

| # | Upstream | Ours | Class | Rec. |
|---|---|---|---|---|
| P-1 | `main`: the distribution transaction only, and a host-alone CLTV leaf on tree nodes (`src/factory.c:266-289`). #508 removes that leaf and puts a payout on every shared output | Design 2: no host-alone path on any shared output (`spec/exit.md` 3.1; `core/tree/checks.c:437-440` refuses any timeout or Merkle root). The solo tree has none at all (3.1a) | (iv) for upstream `main`, which departs from the designer's inversion (1143/26; 1242/1). We and #508 follow the designer | keep |
| P-2 | #508: payouts and the distribution at nSequence `0xFFFFFFFE`; tree nodes at `0xFFFFFFFE`/`0xFFFFFFFF` (branch `src/factory.c:217-230`) | nSequence 1 on tree transactions and payouts; the distribution stays `0xFFFFFFFE` (`core/tree/payout.c:350`; `core/tree/checks.c:770-771`) | (i) owner decision 3 (the free-pin defence, `THREAT-MODEL-2.md` B-8). It also departs from the designer's non-state transactions with no relative lock (1242/1); recorded in `DESIGN-2-BUILD.md` | keep |
| P-3 | #508 pays the member's factory key (`factory_member_payout_spk`) | Pays the member's named payout script (`spec/exit.md` 3.4; `core/tree/checks.c:776-779`) | (i) `spec/exit.md` 3.4; owner, 2026-12-10 | keep |
| P-4 | Tree payout: capacity plus an equal share of the rest, remainder to the fee. Distribution remainder to member 0 | The same split (`core/tree/payout.c:91-109`), checked against #508 by the oracle (`tests/oracle/test_oracle_payout.c`) | same (counted (i): two formulas kept on purpose, D2B-5) | keep |
| P-5 | No payout on a kickoff output | The pair form adds a payout on a one-member leaf kickoff (`core/tree/payout.c:111-123, 274`) | (i) OD-1 (a), `KICKOFF-PAYOUT.md`. This departs from the designer (kickoffs carry no timeout branch, 1143/1) and from #508 | keep |
| P-6 | No rule comparing a payout with what later states pay | Payout invariant enforced (`core/tree/checks.c:868-871`; `spec/exit.md` 3.1) | (iii) | keep |
| P-7 | `main`: the distribution is optional and silently dropped when missing (`src/lsp.c:1300-1306`). #508 makes it and the payouts mandatory | Mandatory: a proposal missing any of them is refused (`spec/exit.md` 3.3; `core/tree/checks.c:825-826`) | (iii) against `main` | keep |
| P-8 | #508: an output with more than 230 members under it silently gets no payout | Refused (`GZ_PAYOUT_TOO_MANY`, `core/tree/payout.c:96`) | (iii) fail closed | keep |

### 2.4 Exits and claim paths

| # | Upstream | Ours | Class | Rec. |
|---|---|---|---|---|
| X-1 | #505: HTLC-success claims on chain from either commitment (`src/channel.c:2743`), armed before the fulfil (`src/client.c:1301-1308`), rebroadcast until buried | Builders exist: `gz_chcl_package` (`core/channel/chan_claim.c:71-136`) and `gz_ch_claim_ladder` (`core/channel/chan_rungs.c:90`). **No program code calls either one**; only unit tests do | **(ii)**, known: D-354-10 [CRITICAL] (`spec/channel.md`), SL2-D3b on the gate list (`docs/notes/d2-open.md` 11) | adopt (our own wiring, already planned as SL2-D3b) |
| X-2 | The sweeper reclaims timed-out outgoing HTLCs (`src/sweeper.c:9, 158`) | **Nothing reclaims a member's own timed-out outgoing payment on chain.** `gz_chcl_package` skips every HTLC that is not a success (`core/channel/chan_claim.c:112`). The member's timeout leaf on the host's commitment exists only as a script (`gz_ch_script_received_timeout`, used at `chan_commit.c:181` and `chan_htlc.c:70`), with no spend builder. Yet `spec/exit.md` P-1 step 5 says "Outgoing payments: reclaimed after expiry" | **(ii)**, not on the gate list | adopt (section 3) |
| X-3 | #504: payee checks, amount at least the invoice and expiry at least tip + 18 (`src/client.c:1335-1347`). The 18 ignores the exit distance upstream's own INV-74 asks for. #511 (branch) gives members their own preimages | Amount check (`core/payment/pay_payee.c:221-224`); the expiry floor is L8a, path length included (`pay_payee.c:231`; `spec/channel.md` L8a), checked again at release (`core/channel/chan_engine.c:410-414`). Members already create their preimages from the secret randomness class (`spec/payment.md` PM-2, PM-3) | (iii) | keep |
| X-4 | A member that does not revoke after a fulfil fails its channel; a claim is armed per commitment | A secret is released only once the HTLC is irrevocably committed and no older host commitment is unrevoked (`core/channel/chan_engine.c:1193`). The S4 record is written before the secret leaves (`:1233`) | (i) `spec/channel.md` L9: a different mechanism for the same goal | keep |
| X-5 | No delay on the host's HTLC-timeout toward a member | CE-1, "the host goes first": nSequence D on that HTLC-timeout (`core/channel/chan_htlc.c:101-111`); the signer refuses any other D (`signer/chan_sign.c:366-381`) | (iii) | keep |
| X-6 | #485/#487: an exit publishes only its own path; signatures are checked on reload (`src/factory_recovery.c:244-325`); a child only after its parent confirms | Path built leaf to root and checked parents-first, anchor last, every step's signature verified (`core/exit/exit_engine.c:151-180, 249-299`); one step at a time (`:1497-1537`) | same (counted (i): our own engine on purpose, IMPORT.md "Not taken") | keep |
| X-7 | The host arms HTLC claims before fulfilling upstream | "No host on-chain channel engine for the router path" (`spec/exit.md`, "Owed") | **(ii)**, known; the host's own money only | adopt (already owed in `spec/exit.md`) |
| X-8 | INV-32: an HTLC expiry is below T0 − R | `expiry_ok` bounds only the tip (`core/channel/chan_engine.c:410-414`); `recv_add` checks only cltv < 5e8 (`:993-994`); `GZ_PAY_CLTV_MAX` at the final hop (`core/payment/pay_payee.c:229`) | (v). Mostly the host's exposure; not checked against `spec/payment.md` | owner (D-upcmp-4) |

### 2.5 Fees and anchors

| # | Upstream | Ours | Class | Rec. |
|---|---|---|---|---|
| F-1 | Tree nSequence `0xFFFFFFFE`/`0xFFFFFFFF`: the next pre-signed level can take the parent's TRUC child slot for free | nSequence 1 on every design-2 transaction (`core/tree/model.c:162`; `core/tree/checks.c:448`; `spec/exit.md` 5.5) | (iii) | keep |
| F-2 | A 240-sat P2A anchor on every commitment | The member's commitment has a member-keyed 330-sat anchor with a pre-signed child; the host's has a P2A. HTLC transactions carry a broadcaster-keyed, host-funded 330-sat anchor (CH-25; `core/channel/chan_commit.c:153-161`; `chan_htlc.c:120-125`). No third party can pin a member's claim | (iii) | keep |
| F-3 | Re-bumping outbids a stranger's child on the P2A within `--max-bump-fee`, with an escalator (`src/cpfp.c:606-676`) | A fresh wallet child at the estimate every tip, never a climb for a member (D-cycle-3, `REPLACEMENT-CYCLING.md` 7.3); the host's climb is `core/exit/exit_hostpath.c` | (i) D-cycle-3. Both have the same coinless anchor-pin gap, and ours states it (`spec/exit.md` 5.4) | keep |
| F-4 | #508: a pre-signed transaction whose input an unconfirmed conflict spends goes as a package that outbids the conflict (`src/cpfp.c`, `input_total_chain`) | Only a confirmed foreign spend is acted on (`core/exit/exit_engine.c:1521-1530`). On a design-2 member path the only possible conflicts are transactions the member co-signed | (v) | keep; re-examine with LH-1 (M3) |
| F-5 | Without an estimate, URGENT is at least 10 sat/vB | Member exit starts at max(estimate, 0.11 sat/vB) (`core/exit/exit_cycle.c:12`); deadline spends use pre-signed ladders (`core/channel/chan_rungs.c:30-90`) | (i) the 0.1 sat/vB test rate (owner, 11 Nov); `spec/exit.md` 5.4 | keep |
| F-6 | 228-output cap per commitment (INV-33) | `GZ_CH_MAX_HTLC` 24; 4 + 4 pending per channel (`core/channel/include/gazpacho/channel.h:92`) | (iii) | keep |
| F-7 | Refuses Bitcoin Core below 29.1 at startup, for its own node | `spec/exit.md` 5.9 says a party MUST treat a server that refuses version 3 or P2A as unusable and raise `chain_no_truc_server` (open point 30). No code does this: the string is in no source file | **(ii)** | adopt (section 3) |

### 2.6 Rotation and renewal (not built here: M10)

| # | Upstream | Ours | Class | Rec. |
|---|---|---|---|---|
| R-1 | `main`: PTLC key handover (`src/lsp_rotation.c:457`), then a close paying every output, members' balances included, to the LSP's wallet (`:780-831`) | `LADDERING-DESIGN.md` 3 (row 148, D3): no member balance ever goes to the host, no key reuse, no handover; one combined close-and-fund transaction (5.3) | (i) owner Q4 (row 4). Upstream follows the designer's handover (1143/26); we decline it on purpose | keep |
| R-2 | Per-factory keys (branch `fix/rotation-keys-1`), not on `main` | Fresh keys per (epoch, index): `spec/safety-rule.md` C7; `spec/signing-round.md` S5 | (iii) | keep |
| R-3 | Branch `fix/rotation-keys-4`: double claim through a released key and an unrevoked old commitment; no rotation with an HTLC in flight; validate before the irreversible close; refuse a close whose old funding is spent; find the close on a pruned node | The combined transaction conflicts with the old factory's path, and there is no key handover. Payments stop from the snapshot (`LADDERING-DESIGN.md` 5.3, 8.6). "Old funding output unspent" and pruned-node lookups are not among 5.3's seven checks | (v): inputs for M10 | adopt as M10 test inputs (D-upcmp-5) |
| R-4 | #494 refuses refresh in place (INV-39); a DW counter save/restore fix | No advance at all (`spec/exit.md` X-I7); `dw_state.c` and `ladder.c` are imported, but nothing outside `core/superscalar` calls them | (iv). Both depart from the designer's in-place DW advance (1143/16). Neither is closer | ask the designer (Q-upcmp-1) |

### 2.7 Penalties and the tower

| # | Upstream | Ours | Class | Rec. |
|---|---|---|---|---|
| W-1 | The host's tower keeps plaintext watches and responses in its database (`src/persist_wt.c:23-49`) and CPFP-bumps penalties from a wallet (`src/watchtower.c:75, 1953`) | A member's key-less tower; blobs encrypted under the txid-derived key (`spec/watchtower.md` 1, 2.1, 9); no coins; the fee comes from the swept value (10) | (i) `WATCHTOWER.md` (owner, 2026-12-06) | keep |
| W-2 | #512 (branch): penalties at 1×, 4× and 16× the rate, with no relative locks, so a holder can send the top rate first | Rung ladders under BIP 68 locks, the fee capped at half the value (`core/channel/chan_penalty.c:68-111`; `spec/watchtower.md` 2.2) | (iii) | keep |
| W-3 | Breach filter skips a transaction confirmed before `registered_height` (`src/watchtower.c` near 1218), so a late watch never fires | A blob stored after its trigger was seen is matched at once (`spec/watchtower.md` 4.1; `program/tower/main.c:507-530`; `tests/tower/regtest_rev2nd196.py`) | (iii) | keep |
| W-4 | #509: scans from a **stored floor**, so after any downtime it reads every block it missed (`src/watchtower.c:1917-1950`). The floor advances even after failed calls | No stored floor. A restart reads only the last `rescan_depth` blocks below the current tip (default 2016, any value up to 1e6; `program/tower/main.c:81, 135, 1160`). The tip advances only after a block is processed (`:771-783`), which is stricter than upstream on failures | **(ii)** (on failed calls we are stricter than upstream) | adopt (section 3) |
| W-5 | Pruned-node handling (on the client side, branch commit `6dfae5b`) | `follow()` returns −1 when `getblock` fails (`program/tower/main.c:773`). A restart rescan below the prune height retries forever, and no new block is processed | **(ii)** | adopt (section 3) |
| W-6 | Reorgs: tip and hash from one call; `getchaintips`; a vanished penalty is detected again | One `getblockchaininfo` call (`program/tower/main.c:727`); the fork point found by comparing hashes (`:733-768`); armed blobs pinned across restarts | same (counted (i): our own tower, `TOWER-BUILD.md`) | keep |

### 2.8 Persistence

| # | Upstream | Ours | Class | Rec. |
|---|---|---|---|---|
| S-1 | SQLite with opt-in per-column encryption; legacy plaintext passes through on read (`src/persist_crypto.c:12-16, 129`) | The whole journal is sealed, each entry bound to its file id and offset (`spec/storage-encryption.md`; `ports/storage/crypto/sc_journal.c`) | (iii) | keep |
| S-2 | #499: stored tree signatures are verified on reload (INV-51) | Signing-round finals are verified again from their bytes on journal replay (`core/signing/signing.c:3137-3146`). The **exit plan** is checked on reload for structure and txids only (`core/exit/exit_engine.c:151-180`, `dec_plan`). Its signatures are verified when the plan is built (`core/node/exitslot.c:917-934`) and are not verified again before broadcast | **(ii)**, partly covered | adopt (section 3) |
| S-3 | #506: lost DB attachments, rows under split ids, a DW counter not saved | One writer, all-or-nothing batches, snapshot fields checked on read (`core/node/chanpart.c:1325-1350`) | (i) `spec/journal.md` 1; `JOURNAL-STEP1.md` | keep |
| S-4 | Crash safety through SQLite transactions; persist before release (INV-22/53) | Two syncs and a sync mark before a confirmation; sends only after it; fsyncgate handling; a torn tail told apart from corruption (`spec/journal.md` 4, 5) | (iii) | keep |
| S-5 | Backup: a whole-DB snapshot; no stale-backup guard (`src/backup.c:355-400`) | Restore epochs; `revoked_high` guard (`spec/safety-rule.md` R6, 9); no old commitment used after a restore (`spec/channel.md` CN-9); penalty records held as tower blobs | (iii) | keep |
| S-6 | — | `spec/journal.md` 11 still says the code builds the clear format, but `program/store_journal.c` uses the sealed one | (v): our text is stale, not a defect | keep (fix the text in the next journal spec pass) |

**Tally** (a row marked "same" is counted in the class named in its cell). (i) 17: T-1, T-3, T-5, N-5, N-6, P-2, P-3, P-4, P-5, X-4, X-6, F-3, F-5, R-1, W-1, W-6, S-3. (ii) 7: X-1, X-2, X-7, F-7, W-4, W-5, S-2. (iii) 22: T-4, T-6, N-1, N-2, N-3, N-4, N-7, N-8, P-6, P-7, P-8, X-3, X-5, F-1, F-2, F-6, R-2, W-2, W-3, S-1, S-4, S-5. (iv) 3: T-2, P-1, R-4. (v) 5: N-9, X-8, F-4, R-3, S-6.

## 3. Every class (ii) row: severity, the place in our code, and the tests today

**Severity** is judged for the day balances unlock. Today every member balance is zero.

| # | Severity | Exact place in our code | Would a test of ours catch it today? | Failing test to write first |
|---|---|---|---|---|
| X-2 | **High once balances unlock** (a safety defect); none today | `core/channel/chan_claim.c:112` (`if (!h->is_success) continue;`). There is no builder for the member's HTLC-timeout package on its own commitment, and none for the received-timeout leaf spend on the host's (`core/channel/chan_script.c:296` is script only) | **No.** `tests/channel/test_channel_claim.c` covers success claims only | A member with one offered HTLC past its expiry goes on chain (a) on its own commitment, (b) after the host publishes its commitment. Assert a valid, signed package that returns the amount to the member's payout script. Today nothing produces it: red |
| X-1 | High once balances unlock; known | No caller of `gz_chcl_package` or `gz_ch_claim_ladder` in `core/node`, `program`, `wallet` | No: unit tests only | Already specified as SL2-D3b and HH-16's program half (P6x) |
| X-7 | Medium, the host's own money | The router path's on-chain engine (`spec/exit.md` "Owed") | No | CYC-6 and CYC-6b (`spec/exit.md` 11) already specify it |
| W-4 | Low. A breach mined during an outage longer than `rescan_depth` is never answered. The revoked output is usually swept by the cheater after W blocks anyway, but a second stage or an unswept output can still be taken | `program/tower/main.c:1160` (`w.base = height - rescan_depth`); no saved last-processed height | **No.** `tests/tower/regtest_tower.py` restarts only within the window | Store a blob, stop the tower, mine the revoked commitment, mine `rescan_depth + 10` blocks, restart, and assert rung 0 is broadcast |
| W-5 | Low. A liveness failure that members see as "behind" (`spec/watchtower.md` 6) | `program/tower/main.c:773` | No | An RPC stub answers "pruned" below height h. Assert that `--check` refuses the node, or that the tower skips with a logged warning and reaches the tip |
| F-7 | Low. A run that meets a pre-28 server loses an exit step's broadcast without a named alert | the chain port (no `chain_no_truc_server` anywhere) | No | A stub server answers "non-standard version" to a version-3 step. Assert the server is marked unusable for exits and `chain_no_truc_server` is raised when none is left |
| S-2 | Low. A signature mis-stored by our own bug would surface only at broadcast. The journal seal rules out outside corruption | `core/exit/exit_engine.c` `dec_plan` (`:759`) | No | Flip one byte of a saved step's signature inside a sealed test journal and reload. Assert the plan is refused at load |

**Why X-2 is a safety defect.** A member pays out through the host. The host neither fulfils nor fails the payment back, then goes on chain, or the member must go on chain. Two cases follow:

- **Before E**, the payment output can be spent only by the host's secret path or the member's timeout path. The member cannot build its timeout spend, so the amount stays locked. It goes to the host if the host ever learns the secret. If a later revocation makes the output a penalty target, the result depends on which commitment it is.
- **At E with no commitment on chain**, the channel payout pays the member in full (`spec/exit.md` P-1 step 6), so there is no loss.

The loss is therefore bounded by the member's pending outgoing payments: at most 4 slots, each at most the balance. It is real member money, and our own spec promises the opposite.

## 4. Recommendation per row

Every row's recommendation is in its table in section 2. Summary:

- **Keep ours:** 43 rows: every (i) and (iii), and P-1, F-4, N-9, S-6.
- **Adopt the idea, our own code and tests:**
  - X-2: a new gate item.
  - X-1 and X-7: already planned.
  - W-4: a stored scan floor in the tower state.
  - W-5: pruned-node detection at `--check`.
  - F-7: `chain_no_truc_server`, open point 30.
  - S-2: verify signatures in `dec_plan`.
  - R-3: as M10 test inputs.
- **Owner:** X-8 (D-upcmp-4) and the placement of the work item (D-upcmp-2).
- **Ask the designer:** T-2 and R-4, one local draft question (Q-upcmp-1).

**Never import back** any (iii) row. Each one is a place where our code refuses something upstream accepts.

## 5. Where this belongs in the plan

The brief places the work item in the milestone before the first signet run with balances (M6 before M7a), unless a class (ii) row is a safety defect, which goes before balances unlock in test builds (M5).

X-2 is such a defect. M5's first DONE-WHEN line needs M4 closed, so the item goes in **M4**. There it sits beside B9d, which turns switches S-B and S-C and already carries SL2-D3b, the claim broadcast X-1 needs. X-2's fix uses the same package and signer purposes.

The work item added to `docs/MILESTONE-PLAN.md` 8:

- **Item:** the upstream comparison (`docs/design-2026-12/UPSTREAM-COMPARE.md`) reviewed, and each class (ii) row fixed or ruled.
- **DONE-WHEN:** "the comparison reviewed; each class (ii) row fixed or ruled".
- **Size:** 2 to 4 builder-days (E), judged against the claim delay term's 2 to 4: X-2's two spends with their signer checks and tests, W-4's stored floor, W-5's check and S-2's load check. F-7 is open point 30's chain-port work, and X-1 and X-7 are already sized in B9d and the host path.

## 6. Decisions (D-upcmp-n)

- **D-upcmp-1 [CRITICAL] X-2 is a safety defect for balances** — position: `spec/exit.md` P-1 step 5 promises that outgoing payments are reclaimed after expiry; no code builds that spend; upstream has it (`src/sweeper.c`) — options: (a) a new item on the balance gate's list beside SL2-D3b, built in B9d's scope with a failing test first; (b) cap outgoing pending value under `UNPROTECTED_MAX` until it is built; (c) rule it acceptable, since the channel payout at E settles it when no commitment is on chain — choice: (a), because only (a) keeps the spec's promise and closes the case where a commitment is on chain; (b) would refuse ordinary payments; (c) leaves member money locked whenever a commitment confirms — revisit when B9d's scope is written.
- **D-upcmp-2 [OPTIONS] Placement of the work item** — position: the brief names the milestone before the first signet run with balances, unless a class (ii) row is a safety defect — options: (a) M4, before balances unlock in test builds; (b) M6, before the signet run; (c) split it: X-2 in M4, the low rows in M6 — choice: (a), one item as the brief asks, because X-2 is a safety defect and M5's DONE-WHEN needs M4 closed; the low rows are small enough to ride with it — revisit if the owner splits it.
- **D-upcmp-3 [OPTIONS] The totals** — position: the new item adds 2 to 4 builder-days to M4 — options: (a) section 0's table and totals carry it, and section 20's table keeps its values (as D-m1close-11 did); (b) change section 20 too — choice: (a), consistent with D-m1close-11: 858.5 to 1,393 without the timed layer, 922.5 to 1,473 with it, M1 to M5 181.5 to 351 — revisit at the next full refresh.
- **D-upcmp-4 [UNCLEAR] HTLC expiry against the end date (X-8)** — position: upstream's INV-32 bounds an HTLC's expiry below T0 − R; our channel engine bounds only the tip against `host_stop_credit` — options: (a) add an expiry cap against E in `recv_add` and `expiry_ok`; (b) rely on `host_stop_credit` and the final hop's `GZ_PAY_CLTV_MAX` — choice: tentatively (b), because design 2's channel payout at E pays the member in full when no commitment is on chain, so a long expiry harms only the host; for the owner — revisit with LH-1 (M3).
- **D-upcmp-5 [DEVIATION] Upstream's rotation fixes as inputs, not defects** — position: renewal is not built (M10); upstream's branch fixes (R-3) are lessons, not differences in shipped code — options: count them as class (ii); count them as (v) inputs — choice: (v), with "old funding output unspent" and pruned-node lookups noted for `LADDERING-DESIGN.md` 5.3's checks when M10 starts — revisit at M10's spec pass.
- **D-upcmp-6 [UNCLEAR] Section 1 is empty** — position: the brief asks for one row for each upstream change since our import; there are none on `main` — options: list the open pull requests as changes; list none and show the open ones apart — choice: none as changes, with the open ones in their own table, because unmerged drafts are not upstream's code and may not be imported — revisit at the next re-import or when upstream `main` moves.

## 7. A local draft question for the designer (not posted)

**Q-upcmp-1** (T-2, R-4). Both implementations build one member per pseudo-Spilman leaf and no Decker-Wattenhofer layer, for a first release with no liquidity sales. Topic 1242 post 1 calls a one-client leaf "pointless" for sales, and topic 1143 relies on DW layers to rebalance in place.

- Is a timeout tree with no DW layer and one client per leaf, using the inversion at every shared output, an acceptable first deployment of SuperScalar?
- Or does it lose a property you consider essential, beyond the liquidity sales it obviously drops?

This question is a draft. Nothing is posted without the owner's say (`docs/KNOWLEDGE-BASE.md` 8).

## 8. Limits of this note

- Read only: no upstream code was built or run. Every upstream behaviour is read from its source, its `CHANGELOG.md` and its `docs/security/` notes. It is not observed.
- Upstream code outside the eight areas was not compared: the gossip, bridge, BOLT 12, JIT and admin RPC code.
- Severities are judgements, for review.
