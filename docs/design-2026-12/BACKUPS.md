# Member backups

**OWNER-APPROVED 2026-12-07. Nothing here is built yet.** The owner approved this backup proposal on 2026-12-07. It resolves [`spec/exit.md`](../../spec/exit.md) CH-20 as its **option C**, which was owner decision P7. `spec/exit.md` CH-20 and `spec/safety-rule.md` R8 on main still say "PENDING OWNER DECISION (P7)"; they are to be brought in line in a later spec change, not edited here. It supersedes one line of [`docs/DESIGN.md`](../DESIGN.md) section 9 ("one copy with the host, one the user can export") and extends CH-19 and [`spec/safety-rule.md`](../../spec/safety-rule.md) R8. Marks: [V] verified, [U] unverified, [I] inference, [P] proposed (see `README.md`).

## 1. The problem, in plain words

A Lightning channel changes state with every payment. Each time, both sides give up the old state. If either side later publishes an old state, the other side can take the whole channel as a penalty. To do that, a member must keep a **penalty record**: the secrets the host handed over for every old state (`spec/exit.md` CH-19).

Now suppose the member's phone is lost and they restore from a backup. If that backup is older than their last payment, it lacks the newest secrets. A dishonest host can then publish a state the member can no longer punish, and take what the member held in that state above what they hold now [V: `spec/safety-rule.md` R8; `spec/exit.md` 6.7].

## 2. How other wallets handle it

| Wallet | What it does | What it accepts |
|---|---|---|
| **LND, static channel backups** | A backup taken "_once_: when the channel is created", "good until the channel is closed". On restore it starts "the Data Loss Protection (DLP) feature in the protocol, which ultimately leads to us recovering the funds from the channel _on-chain_" [V: LND `docs/recovery.md`]. The restored node asks the peer to force-close; it never publishes a state of its own | Only settled funds come back, "not HTLCs" (payments in flight). Copying the live database instead is called dangerous, "as one never knows if they have the latest state" [V: same]. Its last-resort tool to force-close from a backup warns: "If the channel has been updated since the backup creation, another node or a watchtower may issue a penalty transaction, seizing all funds!" [V: same]. So: no punishment of the peer after a restore, and never publish an old state |
| **Core Lightning, peer storage** | Peers store an encrypted backup for each other. Turned on by default in PR #8140, "Peer storage enable", merged 2025-05-16 ("finally enable it!") [V: GitHub ElementsProject/lightning#8140] | The peer holds the copy |
| **Core Lightning, `emergency.recover`** | A static backup file, "updated each time you open a new channel" [V: CLN `doc/beginners-guide/backup.md`] | "static channel recovery requires cooperation with peers and should only be used as a last resort" [V: same] |
| **Phoenix (ACINQ)** | Restoring needs only the seed: "enter the 12-words seed, and you will be back in business" [V: Phoenix FAQ]. Its library sends the peer "an encrypted backup of our channels to allow restoring a wallet from its seed" (`usePeerStorage`) [V: lightning-kmp `NodeParams.kt`] | The library's own warning about out-of-date backups: after restoring from seed, "we must trust our peer to send its latest backup: we can verify that the backup is authentic, but not that it is the latest one" [V: lightning-kmp `Peer.kt`]. With local state, "outdated backups are ignored" [V: same] |
| **Watchtowers** | Not backups. A tower holds answers to the *peer's* old states. It cannot give back the member's own current state, balance or keys. LND's towers "will only backup the `to_local` and `to_remote` outputs from revoked commitments" [V: LND `docs/watchtower.md`]; the rest is [I] | — |
| **Bitcoin Design Guide, automatic cloud backup** | An encrypted backup to the user's own cloud account. "If a wallet supports lightning, it may already have automatic cloud backup enabled for the channel state" [V: bitcoin.design, "Automatic cloud backup"] | Good for "wallets meant for storing smaller amounts". Con: "User needs to trust their OS and cloud storage provider" [V: same] |

**The designer on old backups.** In topic 1242 post 1 (2024-11-04) he warns that "attempts to recover from old backups (e.g. automated cloud backups of mobile phone data) may cause the client to reuse `R`", that is, reuse a signing nonce, "which can leak a private key" [V]. Our signing rules already keep secret nonces in memory only, so no backup ever holds one (`SIGNING-CEREMONIES.md` §2).

## 3. The SuperScalar twist

In Phoenix and Core Lightning the peer that keeps the backup is also the channel partner. Gazpacho's plan is the same: the host keeps the member's encrypted journal (`docs/DESIGN.md` section 9) [V]. But the host is exactly the party that gains if the member restores an old copy. The host chooses which version to hand back.

So **the host's copy is never the only copy** (safety-rule R8: the wallet "MUST NOT present the host's copy as the member's only backup of the penalty data") [V: `spec/safety-rule.md` R8].

Phoenix accepts that trust in ACINQ; its library says so plainly (§2). Gazpacho's design aims for "Self-custody is only real if a client can recover **without** the LSP" [V: superscalar.win, how-it-works/client-recovery], so it does not accept it above a small amount.

**The trust principle (owner, restated 2026-12-07).** Never trust the host. Each member's wallet, and the watchtower working for it, verify everything themselves. A backup the host returns is checked like any other untrusted input, and counts for nothing on its own.

## 4. The design (option C of CH-20, in plain words; owner-approved 2026-12-07)

1. **The phone keeps the full record.** The member's own journal holds the penalty record for every channel, appended at every update, as CH-19 already requires [V: `spec/exit.md` CH-19].
2. **The watchtower is the default independent copy.** At every update the member sends the tower one encrypted blob for the newly revoked state (`WATCHTOWER.md` §4). The same tower also stores the member's encrypted backup blob, so a restored wallet can rebuild its record from the tower alone. The tower is offered at joining, and ours is the default.
3. **An optional automatic encrypted copy to the user's own cloud.** Off by default; one switch at joining or in settings. Encrypted with a key derived from the seed, so the cloud provider reads nothing and a restore needs only the seed and the cloud account. It never holds a secret nonce or a completed commitment of the member's own [V: `spec/exit.md` 6.6, W2; `spec/signing-round.md` section 8].
4. **The host's peer-storage copy, for convenience only.** It speeds up a restore and recovers factories the other copies missed. It never counts as an independent copy [V: CH-19, "the host's peer storage never counts"].
5. **Only a small balance before an acknowledgement.** Until a tower or the cloud copy has acknowledged a write for a channel, the member's balance in it stays at or below `UNPROTECTED_MAX`. Above that, each update counts as done only after the tower or the cloud acknowledges it: no payment secret is released and no received payment is counted before then [V: the mechanism is CH-20 option C, (a) and (b); CH-19 for "treats the update as done"].

**What "acknowledged" means [P].** For a tower: its signed reply naming the blob's locator. For the cloud: a successful write followed by a read-back that matches. A lost write is repaired by the next one, since each write carries every entry the copy has not acknowledged [V: CH-19].

**The value of `UNPROTECTED_MAX` is open.** The spec already uses that name for the cap on payments a coinless member may not afford to claim: "1% of the channel, at most 10,000 sat" [V: `spec/exit.md` 7.6, P-1, "If a step fails"]. CH-OP-4 proposes tying the member's `max_htlc_value_in_flight` to it [V]. Whether the backup cap uses the same value is for the owner [P: same value, so the person learns one number].

## 5. Restore

A restore is treated as **possibly stale until checked** [V: `spec/exit.md` 6.7 item 2, "Assume stale"]:

1. Before reconnecting, the wallet fetches the penalty record from every copy it can reach (tower, cloud, host) and takes the newest **complete** one: an entry for every state number from 0 to its highest [V: 6.7 item 2; CH-19].
2. It never sends `channel_reestablish` or anything else that states how far it got. It sends only `close_request` for every channel and stops payments [V: 6.7 item 2; CH-21]. Like LND's restore, it never publishes a state of its own [V: 6.7, "never publishes its own commitment automatically"].
3. Each channel is shown `at_risk` (`restored_channel_at_risk`) until its close is buried, unless the record found is complete and counts at least as many revocations as the restore guard. Then the channel is protected as usual and shown `restored_channel_closing` [V: 6.7 item 3; R6, R8].
4. If the host does not close, design 2's payouts pay the member at the end date [V: 6.7 item 4].

## 6. What this costs the person

- At joining: one choice, "Keep a copy with our watchtower" (on by default) and "Also copy to my cloud" (off by default) [P].
- Below the cap: nothing changes.
- Above the cap: each payment waits for one small write, about "a few hundred bytes per channel plus 40 bytes per update" in total [V: CH-19 sizes]. If no copy answers, receiving stops with a plain message, and sending out of the channel still works [P].

## 7. Why C and not A or B

- **Option A (require)** keeps the balance at zero until a copy acknowledges. It is the strictest. It blocks a new member's first receive on a tower being up [V: CH-20 option A]. The penalty check recommended A [V: CH-20, "The penalty check recommends A"].
- **Option B (warn)** lets a member who ignores the warning lose up to their whole balance [V: CH-20 option B].
- **Option C** gives A's protection above a small cap and B's ease below it. The later chain re-check recommends C [V: CH-20, "the later re-check recommends C"]. With a tower on by default, almost every member is above the cap only with an acknowledged copy [I].

## 8. Design decisions raised here

- `[OPTIONS] CH-20 option — penalty check: A; chain re-check: C — options: A require, B warn, C softened — choice: C, owner-approved 2026-12-07 (decision P7), with our tower on by default so the cap rarely binds; fail closed above the cap — revisit if tower acknowledgement latency hurts payments, or if towers prove unreliable (then A).`
- `[UNCLEAR] Value of UNPROTECTED_MAX for backups — spec/exit.md uses it for coinless claims (1% of the channel, at most 10,000 sat) — options: same value, a separate smaller value — choice: same value, one number for the person — revisit with CH-OP-4.`
- `[OPTIONS] Cloud copy default — Bitcoin Design Guide: suits smaller amounts, needs trust in the cloud provider — options: on by default, off by default — choice: off by default, since the tower is already the independent copy and the cloud account is another party — revisit after user testing.`
- `[DEVIATION] DESIGN.md section 9 "one copy with the host, one the user can export" — choice: four copies, the host's never counting — revisit only with the owner.`
