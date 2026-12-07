# The watchtower

**The product decision is owner-approved (2026-12-06). The details below are proposed, for review. Nothing here is built yet.** Supersedes rows 2 and 3 of the "Acting without the person" table in [`docs/AWAY.md`](../AWAY.md). Extends [`spec/exit.md`](../../spec/exit.md) CH-19 and proposes to resolve CH-OP-5. Marks: [V] verified, [U] unverified, [I] inference, [P] proposed (see `README.md`).

## 1. What a watchtower is

A **watchtower** (tower, for short) is a server that watches the blockchain while the member's app is closed. When it sees a condition it was told about, it broadcasts a transaction it was given in advance. The classic case: the host publishes an old, revoked channel state, and the tower publishes the penalty that takes the host's side of that state.

## 2. The decision (owner, 2026-12-06)

1. **Key-less.** A tower holds pre-signed transactions only. It holds no spending key and no secret that could move money.
2. **Triggered by the chain or the mempool.** It acts when a given transaction appears in a block, or in the mempool, or when a given height is reached.
3. **A misbehaving tower can only fail to act.** It cannot steal. Since every transaction it holds is already signed and pays where the member chose, the worst it can do is stay silent. superscalar.win states the same property: "it holds no spending keys and no secrets, so a malicious or compromised watchtower cannot steal funds; the worst it can do is fail to act" [V: superscalar.win, deep-dives/watchtower].
4. **Several towers.** We run a public tower. Other people may host their own public towers. A member uses several, so that one dead or dishonest tower is not enough to hurt them. superscalar.win: "a client can run several independent watchtowers; only one needs to be alive" [V: same page].
5. **Keys stay with the member.** A member may run their own always-on node, with their own keys, as their own watcher. A third party never holds a member's keys.

**What this replaces in `AWAY.md`.** Its "watcher holding pre-signed responses" row becomes this tower. Its "watcher holding keys" row ("Avoid unless the watcher is the member's own machine") becomes a firm rule: only the member's own node may hold the member's keys [V: `docs/AWAY.md`, "Acting without the person"].

## 3. Why the product needs one

superscalar.win's security model says: "Client comes online once/month | Funds are always safe; liveness needed only for convenience" [V: superscalar.win, deep-dives/security-model]. Under our spec that is true only if something answers old states much more often. Something holding the member's penalty data must run at least once every **watch interval**, W − B − A − M blocks: "121 blocks with W = 144 on signet" [V: `spec/exit.md` 4.3, "The constants"]. A phone does not reliably do that. A tower does. So the product ships one, and says plainly that once-a-month use is safe only with a tower running [P].

## 4. What a tower stores

| Item | When it exists | Trigger | Source of the design |
|---|---|---|---|
| **One encrypted response blob per revoked host state** | From Slice 2, at every channel update | The revoked host commitment appears | `spec/exit.md` CH-19: "one encrypted blob per revoked host commitment, keyed by that commitment's txid as in BOLT 13's draft" [V] |
| **The response to an old leaf state of the liquidity stock** | Only where a leaf can have old states: from 1.1.0's sales of receiving room. 1.0.0 has no sales, so its leaves are never advanced [V: `docs/DESIGN.md` section 7: "1.0.0 has one member per leaf", and in 1.1.0 "Each sale spends only the host's spare liquidity"] | The old leaf state appears | See §4.2: the designer and superscalar.win differ on what the response is |
| **Design 2's payouts** | From the #508 re-import, for every factory the member is in | Height E (the end date) is reached and the output is unspent | `spec/exit.md` 6.6: the payouts are never revoked, so anything holding them may publish them from E [V]. Adding them to the tower is [P] |
| **The member's backup blobs** | From Slice 2 | None: storage only, fetched by the member on restore | `BACKUPS.md` [P] |

### 4.1 The blob format, after BOLT 13's draft

BOLT 13 is a draft watchtower specification, not part of the Lightning standard. In it:
- the tower is told a **locator**, the "first half of the commitment transaction id" [V: BOLT 13 draft, sr-gi/bolt13];
- the blob is encrypted with ChaCha20-Poly1305 under a key that is a "Hash of the commitment transaction id" [V: same];
- so "the Watchtower does not learn any information about the client's channel unless there is a channel breach" [V: same].

The tower can open a blob only when the revoked transaction itself appears, because only then does it learn the full txid. LND's tower works the same way: it is "only able to decrypt and publish the justice transaction" after a breach [V: LND `docs/watchtower.md`].

**[P] For Gazpacho:** one blob per revoked host commitment, holding the full pre-signed penalty ladder of CH-17 (each rung a replacement of the one below, the fee taken from the swept value). The open part is payment outputs (§6).

### 4.2 Old leaf states: burn or redistribute

- **The designer** (topic 1143 post 16, 2024-10-02): every client in the liquidity stock signs a second, time-locked transaction "with a single `OP_RETURN` output", whose fee "is effectively the entire value of the liquidity stock". He calls it the "burn" transaction. If the host tries to claw back an old state, "the clients can retaliate by simply publishing the burn transaction" [V].
- **superscalar.win** describes a "pre-signed redistribution TX" that "strips the entire L-stock from the LSP and redistributes it to clients" [V: superscalar.win, deep-dives/security-model].

The two differ: the designer's response gives the stock to miners; the site's gives it to the clients. Both punish the host. Per the order of sources (`SOURCES.md`), the designer's post leads, and the site's version is evidence of a later refinement we have not found in the designer's own words [U]. The tower stores whichever response the leaf specification adopts. This matters only from 1.1.0.

## 5. What a tower cannot do

- **Renew or migrate a member.** Moving into the next factory needs the member's own signature on the new factory's tree. A key-less tower cannot give it. `AWAY.md`: "Signing a rotation into a new factory needs the member's key. A watcher without keys cannot do it" [V]. The fallback for a member who misses every rotation is design 2's payout at the end date, or the member's own exit [V: `docs/AWAY.md`; `spec/exit.md` 6.4].
- **Choose a fee.** It publishes what it was given. A penalty is bumped only by the next pre-signed rung (`spec/exit.md` CH-17) [V]. A payout carries a keyless anchor that anyone may bump with a child [V: `spec/exit.md` 6.6, "each with its anchor-only child"]; a tower may do so with its own coin, but need not [P].
- **Claim an incoming payment.** That needs the payment's secret and the member's signature [V: `spec/exit.md` 6.6].
- **Read the member's balance or history** before a breach (§4.1).

## 6. Open points

| # | Point | Where it is decided | Recommendation [P] |
|---|---|---|---|
| TW-1 | **Payment outputs in the blob.** With single-stage payment outputs, every penalty is pre-signed at revocation and fits in a blob. With two-stage outputs whose second-stage txids are unknown, it does not. LND's towers "will only backup the `to_local` and `to_remote` outputs" of a revoked state [V: LND `docs/watchtower.md`] | `spec/exit.md` CH-OP-2 (owner decision P3) and its conflict P6 ("Only under single-stage or option C") | Decide P3 first; the blob follows |
| TW-2 | **Protocol.** BOLT 13's draft, or LND's tower protocol | `spec/exit.md` CH-OP-5 | BOLT 13's draft, since it is written as a cross-implementation draft [I] |
| TW-3 | **How many towers by default**, and which | Owner | Two: ours, and one more the member picks or the app suggests from a list; never only the host's [P] |
| TW-4 | **Liveness.** A dead tower must never be silent. superscalar.win: the tower "surfaces a liveness signal" so one that "has fallen behind or died" can be replaced [V: deep-dives/watchtower] | `spec/local-api.md` | Each tower is asked for its chain tip at every app open and at every update; a tower more than a few blocks behind is shown in the strip as `behind` |
| TW-5 | **Registration timing.** superscalar.win registers each response "as part of the same signing ceremony — there is no separate trip" [V] | `channel.md` (not written) | Send the blob in the same update; under `BACKUPS.md`'s cap, the update waits for the tower's acknowledgement |
| TW-6 | **Linking a member's updates.** In BOLT 13's draft, "the tower will be able to identify him by doing EC recovery on his signed requests" [V: BOLT 13 draft] | `channel.md` | A fresh tower-session key per factory, so towers cannot link factories [P] |
| TW-7 | **Abuse limits on a public tower.** rust-teos sells slots in subscriptions that expire at a block height [U: from the rlsp research notes, not re-read] | Our tower's operation | Free slots per factory up to a cap; a small fee or proof of membership above it [P] |
| TW-8 | **When a blob may be dropped.** Our spec: the watcher runs "until the channel output is spent by a payout or a current commitment" [V: `spec/exit.md` 5.8, "Enforced versus assumed"] | `channel.md` | Keep each blob until that spend is buried B blocks deep |

## 7. Design decisions raised here

- `[UNCLEAR] Old liquidity-stock state: burn or redistribute — designer t/1143 #16: a time-locked burn to an OP_RETURN, the whole stock as fee; superscalar.win: a redistribution to clients — options: (a) burn, (b) redistribute — choice: none now; the tower stores whichever the leaf spec adopts; designer's text leads unless his own later refinement is found — revisit when sales (1.1.0) are specified.`
- `[OPTIONS] Payouts held by the tower — spec/exit.md 6.6: anything holding them may publish from E — options: (a) device watcher only, (b) the tower too — choice: (b), it adds a key-less copy of the member's end-date protection — revisit if payouts ever become revocable.`
- `[OPTIONS] Tower protocol — CH-OP-5 open — options: BOLT 13 draft, LND's protocol — choice: BOLT 13 draft, pending TW-1 — revisit if BOLT 13 stalls or changes its blob format.`
- `[DEVIATION] AWAY.md's key-holding watcher — AWAY.md: "Not recommended" — choice: forbidden for third parties; allowed only as the member's own node (owner, 2026-12-06) — revisit never without the owner.`
