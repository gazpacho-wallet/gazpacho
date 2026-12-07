# Member backups

**OWNER-APPROVED 2026-12-07. Nothing here is built yet.** The owner approved this backup proposal on 2026-12-07. It resolves [`spec/exit.md`](../../spec/exit.md) CH-20 as its **option C**, which was owner decision P7. `spec/exit.md` CH-20 and `spec/safety-rule.md` R8 on main still say "PENDING OWNER DECISION (P7)"; pull request #145 (`tower-spec`, not yet merged) records option C there and specifies the details. Where this page and #145 overlap, #145 governs. It supersedes one line of [`docs/DESIGN.md`](../DESIGN.md) section 9 ("one copy with the host, one the user can export") and extends CH-19 and [`spec/safety-rule.md`](../../spec/safety-rule.md) R8. Marks: [V] verified, [U] unverified, [I] inference, [P] proposed (see `README.md`).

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
2. **The watchtower is the default independent copy.** At every update the member sends each tower a state blob for the newly revoked state and a backup blob carrying every record entry that tower has not yet acknowledged (`spec/watchtower.md` 2.2 and 2.4, #145; `WATCHTOWER.md` §4). The Gazpacho public tower is offered at joining; the person may choose another, their own, or a folder. At least two towers of different operators are advised (`spec/watchtower.md` 7.1).
3. **An optional automatic encrypted copy to the user's own cloud.** In #145's terms this is a folder the person chose, a counting copy (`spec/exit.md` CH-19; `spec/watchtower.md` 7.2). Off by default; one switch at joining or in settings. Encrypted with a key derived from the seed, so the cloud provider reads nothing and a restore needs only the seed and the cloud account. It never holds a secret nonce or a completed commitment of the member's own [V: `spec/exit.md` 6.6, W2; `spec/signing-round.md` section 8].
4. **The host's peer-storage copy, for convenience only.** It can help find factories and trees the other copies do not hold (`spec/exit.md` 6.7 item 5). It never counts as an independent copy and never enters the decision of whether a penalty record is complete [V: CH-19, "the host's peer storage never counts"; `spec/safety-rule.md` R8].
5. **Only a small balance before an acknowledgement.** Until a counting copy (a tower or a folder the host does not control) has acknowledged a write for a channel, the member's wallet refuses an incoming payment, or a fee change, that would make **its balance in that channel plus its pending incoming payments** exceed `UNPROTECTED_MAX`. Above that, each update counts as done only after a counting copy has acknowledged every entry up to it: no payment secret is released and no received payment is counted before then. At or below the cap the copy is written but not waited for (`spec/exit.md` CH-20 (a) and (b), #145).

**What "acknowledged" means.** For a tower: a state counts as written only when that tower has acknowledged **both** the state blob of that revoked state and a backup blob holding its entry, each with a signature over the exact stored bytes (`spec/watchtower.md` 5, #145). For a folder: its write of the state's penalty-file entry and record entry is synced (same section). A lost write is repaired by the next one, since each write carries every entry the copy has not acknowledged [V: CH-19].

**The value of `UNPROTECTED_MAX`.** The same value the spec uses elsewhere: "1% of the channel, at most 10,000 sat" [V: `spec/exit.md` 7.6, P-1, "If a step fails"; #145 CH-20 (a) uses it for the backup cap]. #145 no longer ties `max_htlc_value_in_flight` to it: the member sets that to its capacity, since every counting copy holds every penalty of a state, second stages included (`spec/exit.md` CH-OP-4, #145).

## 5. Restore

A restore is treated as **possibly stale until checked** [V: `spec/exit.md` 6.7 item 2, "Assume stale"]:

1. Before reconnecting, the wallet reads the penalty record of every channel it knows, and of every channel its restore guard lists, from **every copy the host does not control**: the device's own record, every folder, and every tower it knows. It **merges** them: the union of their entries, with the highest revoked number being the largest any copy holds. No single copy's answer is taken alone, so one copy that withholds its newest entries cannot shorten the record. The host's copy never enters this decision [V: `spec/exit.md` 6.7 item 2 on #145; `spec/watchtower.md` 2.4].
2. It never sends `channel_reestablish` or anything else that states how far it got. It sends only `close_request` for every channel and stops payments [V: 6.7 item 2; CH-21]. Like LND's restore, it never publishes a state of its own [V: 6.7, "never publishes its own commitment automatically"].
3. Each channel is shown `at_risk` (`restored_channel_at_risk`) until its close is buried, unless **all** of these hold: the merged record is complete (an entry for every number from 0 to its highest); the restore guard read is the **device's own guard file**, not a copy from an export; that guard lists the channel; and the merged record's highest revoked number is at least the guard's `revoked_high` for it. Then the channel is protected as usual and shown `restored_channel_closing` [V: `spec/exit.md` 6.7 item 3 on #145; `spec/safety-rule.md` R6, R8].
   **It fails closed.** Without the device's own revocation count for a channel (the device was lost, the guard came from an export, or the guard does not list the channel), records found in towers or folders never earn `restored_channel_closing`. The channel stays `at_risk`, and the person is told that completeness after losing the device rests on at least one honest copy, which Gazpacho cannot prove. A tower's state blobs still answer a breach whatever the restore concludes [V: same].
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
- `[OPTIONS] Value of UNPROTECTED_MAX for backups — closed: the same value as spec/exit.md 5.8 and 7.6 (1% of the channel, at most 10,000 sat), as #145 CH-20 (a) sets; it caps balance plus pending incoming payments — revisit if the coinless-claim cap and the backup cap ever need to differ.`
- `[OPTIONS] Cloud copy default — Bitcoin Design Guide: suits smaller amounts, needs trust in the cloud provider — options: on by default, off by default — choice: off by default, since the tower is already the independent copy and the cloud account is another party — revisit after user testing.`
- `[CRITICAL] Restore without the device's guard — #145 6.7 item 3: never count a record complete without the device's own revoked_high — choice: fail closed; the channel stays at_risk until its close is buried — revisit never; it is the rule that stops one withholding copy from passing off a short record.`
- `[UNCLEAR] The held set after an old host-held backup — option C copies penalty data only; a restored member may still need the host to hand back trees and payouts it does not hold (spec/exit.md 6.7 item 5) — options: (a) extend the independent copy to every signed tree and payout, (b) accept — choice: none here; recommend (a) — revisit if towers cannot hold that much data.`
- `[DEVIATION] DESIGN.md section 9 "one copy with the host, one the user can export" — choice: four copies, the host's never counting — revisit only with the owner.`
