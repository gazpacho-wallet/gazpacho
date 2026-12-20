# The watchtower

**The product decision is owner-approved: the key-less tower on 2026-12-06, and shipping it before Slice 2 on 2026-12-07. Nothing here is built yet.** The protocol details are specified in `spec/watchtower.md` of pull request #145 (branch `tower-spec`, not yet merged; built on tentative owner decisions of 2026-12-07). Where this page and that spec overlap, **the spec governs**; this page explains the design in plain words. Supersedes rows 2 and 3 of the "Acting without the person" table in [`docs/AWAY.md`](../AWAY.md). Extends [`spec/exit.md`](../../spec/exit.md) CH-19; CH-OP-5 is resolved by #145. Marks: [V] verified, [U] unverified, [I] inference, [P] proposed (see `README.md`).

## 1. What a watchtower is

A **watchtower** (tower, for short) is a server that watches the blockchain while the member's app is closed. When it sees a condition it was told about, it broadcasts a transaction it was given in advance. The classic case: the host publishes an old, revoked channel state, and the tower publishes the penalty that takes the host's side of that state.

## 2. The decision (owner, 2026-12-06)

1. **Key-less.** A tower holds pre-signed transactions only. It holds no spending key and no secret that could move money.
2. **Triggered by the chain or the mempool.** It acts when a given transaction appears in a block or in the mempool. In the first milestone the only trigger is a revoked host state appearing: the tower holds penalties only. Any other trigger waits until the threat model's experiment EXP-12 shows it cannot be used to grief a member (PR #146, T-4).
3. **A misbehaving tower can only fail to act.** It cannot steal. Since every transaction it holds is already signed and pays where the member chose, the worst it can do is stay silent. superscalar.win states the same property: "it holds no spending keys and no secrets, so a malicious or compromised watchtower cannot steal funds; the worst it can do is fail to act" [V: superscalar.win, deep-dives/watchtower].
4. **Several towers.** We run a public tower. Other people may host their own public towers. A member uses several, so that one dead or dishonest tower is not enough to hurt them. superscalar.win: "a client can run several independent watchtowers; only one needs to be alive" [V: same page].
5. **Keys stay with the member.** A member may run their own always-on node, with their own keys, as their own watcher. A third party never holds a member's keys.

**What this replaces in `AWAY.md`.** Its "watcher holding pre-signed responses" row becomes this tower. Its "watcher holding keys" row ("Avoid unless the watcher is the member's own machine") becomes a firm rule: only the member's own node may hold the member's keys [V: `docs/AWAY.md`, "Acting without the person"].

## 3. Why the product needs one

superscalar.win's security model says: "Client comes online once/month | Funds are always safe; liveness needed only for convenience" [V: superscalar.win, deep-dives/security-model]. Under our spec that is true only if something answers old states much more often. Something holding the member's penalty data must run at least once every **watch interval**, W − B − A − M blocks: "121 blocks with W = 144 on signet" [V: `spec/exit.md` 4.3, "The constants"]. A phone does not reliably do that. A tower does. So the product ships one, and says plainly that once-a-month use is safe only with a tower running [P].

## 4. What a tower stores

| Item | When it exists | Trigger | Where it is specified |
|---|---|---|---|
| **One encrypted state blob per revoked host state**, holding every penalty of that state: the `to_local` penalty, one per payment output, and one per payment output's second stage | From Slice 2, at every channel update | The revoked host commitment appears, or one of its fixed-txid HTLC transactions | `spec/exit.md` CH-19; `spec/watchtower.md` 2.1 and 2.2 (#145) |
| **The member's backup blobs**: one per revoked host state, each carrying every penalty-record entry this tower has not yet acknowledged | From Slice 2 | None: storage only, read by the member after a restore | `spec/watchtower.md` 2.4 (#145); `BACKUPS.md` |
| **The response to an old leaf state of the liquidity stock** | Not in the first milestone: its leaves never advance. From the sales of receiving room in 1.0's receiving-room phase [V: `docs/DESIGN.md` section 7: one member per leaf in the first milestone; with sales, "Each sale spends only the host's spare liquidity"] | The old leaf state appears | `spec/watchtower.md` 2.3 (kind 3, reserved); `spec/exit.md` open point 36; §4.2 below |

[MILESTONE-ONLY] MT-50, No penalty or poison on the tree. Here: no old leaf state for a tower to answer. Real 1.0: no poison on chained sale steps under the current state (02 C-2); with the timed layer, a single-input poison for every output descended from a replaced state (03 TLV-3). Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/03-timed-levels.md` 4.

**Not stored: design 2's payouts.** The payouts are never revoked, so anyone holding them could publish them from the end date E (`spec/exit.md` 6.6) [V]. But in the first milestone a tower does not hold or publish them: the member's own watcher does (`spec/watchtower.md` 12, #145). The reason is the threat model's T-4: a tower that held tree or payout transactions could publish them early and force an on-chain exit, so a tower holds penalties only until EXP-12 says otherwise (PR #146).

### 4.1 The blob format, after BOLT 13's draft

BOLT 13 is a draft watchtower specification, not part of the Lightning standard. In it:
- the tower is told a **locator**, the "first half of the commitment transaction id" [V: BOLT 13 draft, sr-gi/bolt13];
- the blob is encrypted with ChaCha20-Poly1305 under a key that is a "Hash of the commitment transaction id" [V: same];
- so "the Watchtower does not learn any information about the client's channel unless there is a channel breach" [V: same].

The tower can open a blob only when the revoked transaction itself appears, because only then does it learn the full txid. LND's tower works the same way: it is "only able to decrypt and publish the justice transaction" after a breach [V: LND `docs/watchtower.md`]. LND's towers "will only backup the `to_local` and `to_remote` outputs" of a revoked state [V: same], so Gazpacho uses its own plaintext format (`spec/watchtower.md` 2.2, #145).

**Payment outputs are covered.** The owner's tentative decision of 2026-12-07 (P3) is option C of the chain re-check: two-stage payment outputs with **fixed second-stage txids**, and one penalty per output. Every second-stage txid is then known when the state is signed, so every penalty, second stages included, is pre-signed at revocation and held by the tower (`spec/exit.md` CH-OP-2, P3, P6 on #145; `spec/watchtower.md` 2.2). Each penalty is a ladder of pre-signed rungs, each replacing the one below, with its fee taken from the value it sweeps (`spec/exit.md` CH-17).

### 4.2 Old leaf states: burn or poison

The designer gives two responses to a host that publishes an old leaf state:
- **Topic 1143 post 16 (2024-10-02):** every client in the liquidity stock signs a time-locked "burn" transaction "with a single `OP_RETURN` output", whose fee "is effectively the entire value of the liquidity stock"; "the clients can retaliate by simply publishing the burn transaction" [V].
- **Topic 1242 post 1 (2024-11-04), his later refinement:** the old state is "poisoned". A "poisoning" transaction "splits the LSP liquidity stock amongst all the clients" and is valid before the old state's relative timelock runs out [V].

superscalar.win's "pre-signed redistribution TX", which "strips the entire L-stock from the LSP and redistributes it to clients" [V: superscalar.win, deep-dives/security-model], follows the later post. By `SOURCES.md`'s rule (a later post of the designer's changes an earlier one), the poisoning transaction leads. The choice is left to `spec/exit.md` open point 36, as #145 does. It matters only from 1.0's receiving-room phase.

## 5. What a tower cannot do

The full list is `spec/watchtower.md` 12 (#145). In plain words:
- **Renew or migrate a member.** Moving into the next factory needs the member's own signature on the new factory's tree. A key-less tower cannot give it. `AWAY.md`: "**Signing a rotation into a new factory** needs the member's key. A watcher without keys cannot do it" [V]. The fallback for a member who misses every rotation is design 2's payout at the end date, published by the member's own watcher, or the member's own exit [V: `docs/AWAY.md`; `spec/exit.md` 6.4].
- **Pay a fee.** A tower never pays a fee, holds no coins and never adds a child transaction (`spec/watchtower.md` 10, #145). Everything it publishes pays its own fee out of the value it sweeps, which is the cheating host's. Above a penalty's top rung it can do nothing more; an unlocked member can.
- **Publish the payouts at E.** Not stored in the first milestone (§4).
- **Claim an incoming payment.** That needs the payment's secret and the member's signature [V: `spec/exit.md` 6.6].
- **Read the member's balance or history** before a breach (§4.1).

## 6. Points specified in `spec/watchtower.md` (#145)

These were open in the first version of this page. #145 now specifies them; the spec governs, and this table only says where.

| # | Point | Where it is specified |
|---|---|---|
| TW-1 | **Payment outputs in the blob.** Closed: option C covers every penalty (§4.1) | `spec/watchtower.md` 2.2; `spec/exit.md` CH-OP-2, P3, P6 (#145) |
| TW-2 | **Protocol.** BOLT 13's draft locator and encryption, with Gazpacho's own plaintext, over BOLT 8 | `spec/watchtower.md` 2.1, 3 |
| TW-3 | **How many towers.** At least two, of different operators; the Gazpacho public tower is offered by default at joining; a tower run by the host never counts | `spec/watchtower.md` 7.1, 7.2, 8 |
| TW-4 | **Liveness.** A tower is live only if its signed tip is at most 2 blocks behind the member's and it answers a fresh challenge over a stored blob's bytes. superscalar.win asks for the same: a tower "surfaces a liveness signal" [V: deep-dives/watchtower] | `spec/watchtower.md` 6 |
| TW-5 | **Registration timing.** Blobs are sent at every revocation; above `UNPROTECTED_MAX` the update waits for the acknowledgement. superscalar.win registers each response "as part of the same signing ceremony — there is no separate trip" [V] | `spec/watchtower.md` 2.2, 5; `spec/exit.md` CH-20 (#145) |
| TW-6 | **Linking a member's updates.** One random session key per tower and factory. BOLT 13's draft warns "the tower will be able to identify him by doing EC recovery on his signed requests" [V: BOLT 13 draft] | `spec/watchtower.md` 3.1, 9 |
| TW-7 | **Abuse limits on a public tower.** Free in the first milestone, protected by stated quotas and rate limits; a paid tier may come later | `spec/watchtower.md` 11 |
| TW-8 | **When a blob may be dropped.** Each blob carries `retain_until`; the member extends it while the channel output is unspent | `spec/watchtower.md` 2.5 |

## 7. Design decisions raised here

- `[UNCLEAR] Old liquidity-stock state: burn or poison — designer t/1143 #16: a time-locked burn, the whole stock as fee; his later t/1242 #1: a poisoning transaction that splits the stock among the clients; superscalar.win follows the later post — options: (a) burn, (b) poison — choice: none here; the later post leads by SOURCES.md's rule; settle with spec/exit.md open point 36, as #145 does — revisit when sales (1.0's receiving-room phase) are specified.`
- `[OPTIONS] Payouts held by the tower — spec/exit.md 6.6: anything holding them may publish from E; spec/watchtower.md 12 (#145): not stored in 1.0.0; threat model T-4 (#146): a tower holding tree or payout transactions could grief by early broadcast — options: (a) the member's watcher only, (b) the tower too — choice: (a) for 1.0.0, the safe choice — revisit after #146's EXP-12 shows which triggers cannot grief.`
- `[OPTIONS] Tower fees — designer: the host pays (t/1143 #26, t/1242 #1); spec/watchtower.md 10 (#145): a tower never pays, holds no coins, never adds a child — choice: every published transaction pays from the value it sweeps; no own-coin bump — revisit only if penalties ever need child bumps.`
- `[DEVIATION] AWAY.md's key-holding watcher — AWAY.md: "Not recommended" — choice: forbidden for third parties; allowed only as the member's own node (owner, 2026-12-06) — revisit never without the owner.`
