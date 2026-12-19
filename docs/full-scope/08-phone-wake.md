# 8. Waking phones (LSPS5-style push through the host)

Design proposal, draft 2, 2026-12-10. Not in force. For review before any spec or code.

**Status in one paragraph.** Gazpacho today is a desktop program with a local web interface. It tells its person things through countdowns in the app and, by owner decision Q11 (2026-12-08), desktop notifications "from the program itself ... nothing leaves the computer". There is no phone app and no way for a host to wake anything. The designer's whole UX assumes phones that the host wakes through Apple's or Google's push service, registered with the host as LSPS5 webhooks. This file designs that for the later phone port: a wake token registered with the host, a push relay that sees nothing but a token, a push that carries no secret and no reason, and a phone that reconnects to the host to learn why it was woken. Safety never depends on a wake (owner refinement, register row 241): penalties are the tower's job and the end-date payout pays a member who never wakes. What a missed wake costs is time and missed chances, counted below, never the balance. **The platform: the owner's tentative Q16 (a) (2026-12-09) is desktop first with a default watchtower, and this draft follows it** (draft 1 recommended a phone companion without noting that this reversed Q16; review of 2026-12-10, M2 and M3). Q16 (a) is a **[DEVIATION]** from the designer, raised by the independent check of 2026-12-10 (its M8): the designer's target is the phone ("The mobile app is ***the*** target use-case", 1143/3), while Gazpacho is desktop-first (Linux first, register row 243). Whether a phone client, or a phone companion to the desktop program, is in the real 1.0 decides more than this file: without woken phones, rotation needs windows as long as a day (feature 4), and most liquidity sales that need an offline leaf partner fall back to on-chain channels (1143/7). **In the real 1.0 under Q16 (a):** the host's side of waking (registration, the webhook sender, `wake_reasons`) and the push relay's protocol, so that a later phone client works with any host, plus the desktop's own notifications (Q11); this is how this draft reads the "waking" of the owner's tentative Q21 (a), for the owner to confirm. **After the real 1.0:** the phone client or companion and its unattended signing. Lane: **FAST** for the push path itself (no keys, no money); the phone's unattended signing when woken is **SAFE**.

Marks: [V] verified first-hand, with the source; [U] unverified; [I] our inference; [P] proposed here.

## 1. What it is and why

Many of a member's duties fall at moments the host chooses: a payment arriving, a co-signature for a neighbour's liquidity purchase, a daily rotation window, a lobby's signing round. A desktop program left running is there for them. A phone is asleep in a pocket. Phones get woken by the operating system's push services; messaging apps rely on it.

The design: the host knows how to wake each phone, the phone wakes, connects, does its part within a few seconds, and sleeps again.

**Who gains.** The member gets payments received while the phone is locked, renewals that happen by themselves, and a share of the host's liquidity business. The host fills factories with phone users, who are most users. Neighbours in a leaf gain, because a woken co-signer lets their liquidity purchase stay off chain.

## 2. The designer's version

**Phones are the target.** "The mobile app is ***the*** target use-case" (Delving 1143/3) [V: as read by the independent check]. The 1242/2 notes are the designer's own post, "very rough" by his own word, and are treated here as his design, not as secondary material (correcting `docs/LIFECYCLE.md`, which calls them secondary).

**Phones can be woken.** "It turns out that software running on mobile phones can be made to come online via Android or iOS application notification mechanisms, thus in practice the onlineness of mobile clients can be reasonably high. Nevertheless, mobile phones may occassionally drop off network at times" (Delving 1242/1, section Introduction; spelling as in the source) [V].

**Through the host, by LSPS5.** "From the point of view of the LSP, the LSP can simply expose [LSPS5][]. Any Bitcoin Lightning wallet app which can afford to run a webserver can register webhooks via LSPS5 that then cause messages to be sent to the specific client mobile app" (Delving 1242/2, section Preface: The Mobile Phone Environment) [V].

**The time budget.** "In SuperScalar, we require that clients also perform MuSig2 signing whenever the LSP signals a change in some subtree, which requires at least one and a half roundtrips (and probably two roundtrips to return the completed signature). I am uncertain at this point if it is possible to send small TCP bytestreams from the mobile app to the LSP during handling of an incoming message." And: "proper payment according to the BOLT spec requires a grand total of at least 3.5 round trips (2 roundtrips to irrevocably commit to the HTLC, then 1.5 roundtrips to resolve the HTLC) and requires two ECDSA signing sessions each for client and LSP." (same section) [V]. He adds that Signal "suggests that when a message is delivered, the app is given enough CPU power to at least perform decryption" [V].

**Scheduled wakes.** Terms shown at opening: "Your device must have Internet connectivity and this app must have notification permission at this time." The host "wakes them up at the appropriate time to complete the signing session" (Delving 1242/2, section Standard Account Open) [V]. Maintenance: "The LSP will automatically awaken the app at those times" (section Monthly Maintenance Fee Flow) [V].

**Locking clients for liquidity moves.** "if the client leaf partner is offline, the LSP just falls back to opening an onchain JIT channel ... try to wake up `C` and `D` and take the `L` liquidity from their leaf, but if that fails due to offlineness of `C` or `D` then just fall back". A better strategy may borrow from "optimistic locking implementations of transactional memory": "Once you have locked a client (i.e. checked it is online and reserved its participation in this transfer) you can then check if you can do the liquidity movement ... Most requests will only lock a client and its leaf partner, so this will have high concurrency." (Delving 1143/7) [V].

**Paying the woken neighbour.** "as `B` is required to come online, `B` should still be compensated somehow" (Delving 1242/1, section Incentivizing Onlineness) [V]. When a needed client is offline, "the LSP does have to fall back to alternate methods, such as onchain. This can lead to onchain fees needing to be paid, which the LSP would pass on to `A`" (section `A` Needs Inbound Liquidity, Badly!) [V].

**Grouping by uptime.** The host can "bin them according to what time of a 24-hour day they are most likely to be online" (section Client Grouping) [V].

**Never waking is a way to leave.** Under the inversion, "the client app simply disconnects from the LSP and ignores requests from the LSP to wake up and connect, so that the LSP is forced to evict the unresponsive client" (Delving 1242/2, section The User Concepts) [V].

**LSPS5 itself** (read at the commit the designer links, 2026-12-10) [V]: methods `lsps5.set_webhook`, `lsps5.list_webhooks`, `lsps5.remove_webhook`; notifications `lsps5.webhook_registered`, `lsps5.payment_incoming`, `lsps5.expiry_soon`, `lsps5.liquidity_management_request`, `lsps5.onion_message_incoming`. Bodies carry no amounts; only `expiry_soon` has a parameter (a block height). The URL must include "A valid authorization for the LSP to wake the client." Notifications are signed, and the delivery service "MUST check that the timestamp is within 10 minutes". "An LSP implementation must avoid sending multiple LSPS5 notifications of the same `method`", with a timeout "measurable in hours or days". On privacy: "The current LSPS5 design requires that the LSP reveal its node ID and signature to the notification delivery service."

**Where the designer is silent.** Which push service; what the push contains; the delivery service's operator; desktop users; what happens when the host never wakes a client beyond eviction.

## 3. Where Gazpacho stands today

- **A desktop program, against the designer's phone target.** This is the platform mismatch the independent check of 2026-12-10 recorded as M8, for the owner. Gazpacho runs on a computer with a local web interface (`docs/DESIGN.md` 13; `docs/OPEN-QUESTIONS.md` Q3: "Linux only, or Windows and macOS too, and when phones") [V]. No phone build exists.
- **`docs/AWAY.md`** (2026-11-11): "Phone push notifications, alarms | A mobile app | Later, with the mobile app" [V]. "Signing a rotation into a new factory needs the member's key. A watcher without keys cannot do it" [V]. To investigate: "Phone operating-system limits on background work, for the mobile app" [V].
- **Owner decision Q11** (2026-12-08, register row 236): "desktop notifications from the program itself, asked once with the reason; browser notifications as the fallback; nothing leaves the computer" [V: owner decisions record, 2026-12-08].
- **Refinements** (2026-12-08, rows 238 to 245) [V]: "Safety never depends on a notification: watcher/tower handle money deadlines; notifications are extra" (row 241); "Notifications say only 'Gazpacho needs you' by default; amounts and details only inside the app" (row 242); "Linux first; macOS/Windows packaging later; headless hosts may get another channel later" (row 243); members are notified before a host forces them out (row 240).
- **The tower** (`docs/design-2026-12/WATCHTOWER.md`; `spec/watchtower.md`): key-less, holds penalties only in the first milestone, "Making the default a tower rather than a folder is what lets a phone that is off for weeks still be answered for" (`watchtower.md`, rationale) [V]. It does not hold payouts (WATCHTOWER.md 4, T-4) [V].
- **Signing rules.** Secret nonces live in memory only; after a restart an item whose nonce was sent "can never be signed" (`spec/signing-round.md` S2, quoted in SIGNING-CEREMONIES.md 2) [V]. "A phone that sleeps between monthly migrations gains nothing" from pre-shared nonces (SIGNING-CEREMONIES.md 4.1) [V]. Migration is "a window, not a meeting" (4.3) [V].
- **Laddering** (`LADDERING-DESIGN.md` 6.3): notifications per window, in-app and desktop; "Phone push (the designer's notification mechanism, LSPS5-style webhooks ...) needs a mobile app and a wake-up service. It stays later ... A push through the host would also tell the host when the device wakes; that is weighed when it is designed" [V]. 6.1: "A locked program signs nothing" [V].
- **`docs/OPEN-QUESTIONS.md` Q7:** "A phone must have the app open during the signing window to move into a new factory. Is a companion device ... the answer, and when?" [V].
- **Signing modes** (`docs/DESIGN.md` 11, owner decision 16d): A signs automatically; B asks for the passphrase; C unlocks one lobby's keys at join (the default) [V].
- **The chain view after a wake** (`spec/exit.md` 4.6): a tip counts only with checked headers and two operators; "For `GRACE_S` after a start, a wake or a reconnection, a trigger fired by the clock term alone waits for the view" [V].

## 4. Transactions and who signs each

**No on-chain transaction.** A wake moves nothing. What the phone does once awake (sign a channel update, co-sign a leaf, join a rotation round) uses the transactions of `06-wider-lightning.md`, `02-liquidity-sales.md` and `04-rotation-laddering.md`, unchanged.

**Messages instead** [P]. Gazpacho messages are new kinds (numbers assigned at spec time).

| Message | From → to | Over | Carries | Never carries |
|---|---|---|---|---|
| `wake_register` (as `lsps5.set_webhook`) | Phone → host | BOLT 8, the member's connection | Relay URL with a wake token; an app name | Device id, push handle, amounts |
| `wake_registered` | Host → phone | BOLT 8 | The registration, signed by the host | — |
| `wake_list`, `wake_remove` | Phone → host | BOLT 8 | As LSPS5 | — |
| Webhook POST | Host → push relay | HTTPS (Tor optional) | The token (in the URL); a body encrypted to the phone: the host's node signature and a timestamp | Method name in clear, amounts, member id |
| Push | Relay → Apple, Google, or a UnifiedPush distributor → phone | The platform's service | An opaque blob, or nothing ("content-available") | Anything the phone has not encrypted |
| `wake_reason` | Phone → host, after reconnecting | BOLT 8 | "Why did you wake me?" | — |
| `wake_reasons` | Host → phone | BOLT 8 | A list: pending payment, co-sign request with lock id and expiry, rotation window open, lobby round, host notice (`09-host-notices.md`), forcing notice (row 240) | — |
| `lock_grant` / `lock_release` | Host ↔ phone | BOLT 8 | The 1143/7 lock: a participation reserved for one operation, with an expiry | — |

**Wake token.** 32 random bytes per host per device, made by the phone. The relay maps the token to the device's push handle. The host learns only the relay's URL and the token [P].

## 5. States and paths

### 5.1 Registration states

| State | Entered when | Left when |
|---|---|---|
| Unregistered | Default; or wakes turned off | The person turns wakes on for a host |
| Registered | `wake_registered` received and saved | Removed by the phone; token rotated; host forgets (detected at reconnection by `wake_list`) |
| Suspended | Relay reports the token over its rate limit; or the person mutes a host | The person unmutes; next day |

### 5.2 One wake

1. The host has a reason (a held payment, a lock request, a window).
2. It POSTs to the relay. The relay checks the token and its rate limit and pushes.
3. The phone wakes, checks the timestamp (10 minutes, as LSPS5) and the host's signature inside the blob. A bad one is dropped silently [P].
4. The phone connects to the host (BOLT 8), sends `wake_reason`, and gets the list.
5. It brings its chain view up to date: headers since its last tip from two operators (`exit.md` 4.6). Without a counted tip it does nothing that depends on a date [V: 4.6; P].
6. It does each task that fits its budget and its consent (Q10 policy, register row 235): a payment (`06-wider-lightning.md`), a co-signature under a lock (`02-liquidity-sales.md`), a check-in for a rotation (`04-rotation-laddering.md`).
7. It journals what it did, writes the activity entry (row 234), and sleeps. A notification to the person says "Gazpacho needs you" only if something needs the person (row 242).

### 5.3 The time budget [I]

| Task | Round trips | At 150 ms per round trip | Over Tor (about 1 s) |
|---|---|---|---|
| BOLT 8 connect (handshake) | 1.5 | 0.2 s | 1.5 s |
| `wake_reason` | 1 | 0.15 s | 1 s |
| Chain view (headers from two operators) | 2 (parallel) | 0.3 s plus bytes | 2 s |
| Receive a payment (designer: 3.5 round trips) | 3.5 | 0.5 s | 3.5 s |
| Tower acknowledgement before release, above `UNPROTECTED_MAX` (`channel.md` L9) | 1 to the tower | 0.15 s | 1 s |
| One co-signature of a leaf state (designer: 1.5 to 2) | 2 | 0.3 s | 2 s |
| **A woken payment, total** | about 9 | about 1.4 s | about 9 s |

The operating systems' background limits are not verified here: iOS gives a notification extension a short time and limits networking [U]; Android's high-priority messages give a short window and need a foreground service for longer work [U]. A payment fits in either at plain network speed. A rotation round does not: forming a factory signs many items with many people, and the designer's common phase lasts "several seconds or minutes, up to an hour or two" (Delving 1242/2, section Monthly Maintenance Fee Flow) [V]. Because secret nonces live in memory only (S2), a phone killed mid-round aborts the round for its items; the round restarts without it. That costs a retry, never money [V: SIGNING-CEREMONIES.md 2].

So: **payments and single co-signatures by wake; rotations by a window the person is told about** (LADDERING-DESIGN.md 6.3), or by a companion device (Q7) [P].

### 5.4 Locks (1143/7)

The host sends a lock request inside `wake_reasons`. The phone answers `lock_grant` with an expiry (proposed 60 s). The host collects the locks it needs (usually the buyer and its leaf partner), runs the signing, then releases. A lock that expires releases itself. If a needed member does not wake within `WAKE_WAIT` (proposed 30 s), the host falls back on chain, as the designer says [P].

### 5.5 Path table

| # | Trigger | Who acts | End state | Worst loss per party |
|---|---|---|---|---|
| K1 | Normal wake for a payment | Host, relay, phone | Payment received | None |
| K2 | Push delayed or dropped by the platform | Host holds the payment to its node's limit, then cancels | Payer's payment fails | None (payer retries) |
| K3 | Phone wakes but cannot connect | — | As K2 | None |
| K4 | Phone killed mid-update | Reconnection rules (`channel.md` 12) | Update completes or is undone | None |
| K5 | Phone killed mid-round | Round aborts its items (S2) | Round restarts without it | Member: a missed window |
| K6 | Lock granted, phone dies | Lock expires | Host falls back on chain or picks others | Buyer: on-chain fee passed on (designer) |
| K7 | Host never wakes the member | Member's own schedule; tower; design-2 payout | Member left behind, paid at E | Time; never the balance (6) |
| K8 | Host wakes the member too often | Phone and relay rate limits; person mutes | Wakes ignored beyond limit | Battery |
| K9 | Third party posts to the relay with a stolen token | Phone rejects the unsigned or stale blob; the person rotates the token | Nothing happens | Battery |
| K10 | Relay down | Host's POST fails | As K7 for that wake | As K7 |
| K11 | Phone restored from backup | Re-registers with a fresh token | Old token dead | None |
| K12 | Reorg during a woken task | Chain view rules (`exit.md` 4.6) | As without the wake | As without the wake |

## 6. Accounting to the satoshi

**No satoshi moves in a wake.** The push, the relay and the token touch no coin.

**Why no satoshi can be lost if no wake ever arrives** (owner refinement, row 241):
- **Revoked states** are answered by the tower from blobs held since each update (`spec/watchtower.md`), within the watch interval of 121 blocks on signet (`exit.md` 4.3) [V].
- **The end date.** Under design 2, at E the pre-signed payouts pay the member; the host gets nothing (`exit.md` 4.4) [V]. Nobody else can spend the member's channel output except by the host's current commitment, which pays the member its balance, or a revoked one, which the tower answers [V: `exit.md` 4.4]. A payout not yet broadcast waits safely for the member's app.
- **Released payments.** A phone that released a secret and then sleeps must go on chain by `go_on_chain_by(h)` if the host does not remove the payment (PM-16). This is the one date a woken task can create. The phone schedules a local alarm for it, and above `UNPROTECTED_MAX` it releases only after the tower acknowledged (L9). Whether the tower should also hold that claim is an open option (10) [I].

**What a missed wake costs** (a count, not a loss). Example: capacity 100,000 sat, balance 42,000 sat, as `LADDERING-DESIGN.md` 4.4; signet; 0.1 sat/vB.

| Missed | Cost to the member | Cost to others |
|---|---|---|
| One rotation window | Nothing; the next day's window is tried (designer: "another chance on the succeeding day") | Nothing |
| Every rotation window of the dying period | Left behind. Paid the capacity, 100,000 sat, at E with nothing to sign, the payout fee prepaid by the host (P(r) = 253 sat at 0.1 sat/vB, on the host's side); or 42,000 sat earlier if the host forces it out (H6), at the host's cost. The money is then on chain, out of Lightning, from E_wd to E and after. Getting back in costs a new join (members put nothing in at creation) and moving the coin in [V: LADDERING 4.3, 7.1; `exit.md` 5.9] | The host locks its capital until E and pays the forcing fees or loses the spread between capacity and balance |
| A co-signature for a neighbour's liquidity purchase | The compensation it would have earned (designer, Incentivizing Onlineness) | The buyer: an on-chain JIT channel instead. Its funding at 0.1 sat/vB, about 154 vB with one input and two P2TR outputs, is about 16 sat on signet [I], plus the host's margin; the designer: costs "the LSP would pass on to `A`" |
| Its own liquidity purchase | The same fallback, paid by itself | — |
| An incoming payment | Nothing; the payer's payment fails back | The payer retries |
| A lobby signing round | Its seat goes to an understudy (`DESIGN.md` 11, decision 16e) | A restart for the others |

Conservation holds trivially: no transaction, so Σ(changes) = 0 for every wake.

## 7. What must be online when

| Party | When |
|---|---|
| Phone | Reachable by its push service; online for seconds per wake; online for the whole rotation window when it renews |
| Host | Always; it sends the webhook |
| Push relay | Always; if down, wakes fail, nothing else |
| Apple, Google or the UnifiedPush distributor | As the platform |
| Tower | Within every watch interval, independent of any wake |
| Member's watcher | For payouts at E and for released-payment claims: the phone, when it next runs |
| Desktop program | Running or not; no wake exists for it (section 10) |

## 8. Threat model

| Actor | What it can do | The answer |
|---|---|---|
| Hostile host | Never wake a member (to leave it behind, or to make purchases go on chain at the buyer's cost) | Safety does not depend on it (6). The app shows the next window from the terms, by its own clock, and a desktop or phone notification of its own at that time (row 241, LADDERING 6.3). Missed wakes per host are counted and shown [P] |
| Hostile host | Wake too often (battery, tracking when the phone is online) | Relay and phone rate limits; one wake per reason per window, as LSPS5's "avoid sending multiple ... of the same method"; the person can mute a host |
| Hostile host | Learn when the phone is online | It already sees connections. A wake adds little. Answering only on reconnect (not in the push) keeps the push service out of it |
| Push relay operator | Learn that some host wakes some device, and when; drop wakes | With the blob encrypted to the phone and the signature checked by the phone, the relay learns the token, timing and size, not the host [P]. LSPS5 as written lets it learn the host's node id; this design departs from that (10). Dropping wakes is K10 |
| Apple, Google | Learn that the app got a push, and when; drop it | No content in the push; UnifiedPush or ntfy for those who avoid Google [U: iOS has no such option] |
| Hostile third party | Spam the relay with a leaked token | Phone rejects unsigned or stale blobs; per-token rate limit; token rotation |
| Sockpuppet members | Grab locks to block a buyer's purchase | Locks expire; a host may skip a member whose grants fail repeatedly; the host's business |
| Stealing operator (someone holding the phone) | Wake the phone to sign | A woken phone signs only within standing consents (Q10) and the signing mode's rules; mode B never signs while locked [V: DESIGN 11] |

## 9. Spec changes

| Spec file and section | Change |
|---|---|
| New `spec/wake.md` | Registration messages, the token, the relay's duties and limits, the encrypted blob, the phone's checks, `wake_reasons`, locks |
| `spec/messages.md` | `wake_register`, `wake_registered`, `wake_list`, `wake_remove`, `wake_reason`, `wake_reasons`, `lock_grant`, `lock_release` (new kinds, numbers at spec time) |
| `spec/terms.md` | Whether a host offers wakes; its relay policy; `WAKE_WAIT`; the lock expiry; the rotation window time (also in `04-rotation-laddering.md`) |
| `spec/local-api.md` | A wake setting per host, off by default on desktops; the person's mute; the count of missed wakes |
| `spec/exit.md` 4.6 | The chain view after a wake: the shortest way to a counted tip (headers from two operators) before any date-based act |
| `spec/payment.md` 9 | A phone that released a secret keeps a local alarm for `go_on_chain_by(h)` |
| `spec/watchtower.md` 12 | Option: hold a released payment's claim (section 10) |
| `docs/AWAY.md` | Row "Phone push notifications" → points here |

## 10. Options and recommendation

- `[DEVIATION] Desktop first for the real 1.0 (owner Q16 (a), tentative 2026-12-09) — designer: "The mobile app is the target use-case" (1143/3), phones woken through LSPS5 (1242/2); independent check M8 — options: (a) a phone client in the real 1.0; (b) a phone companion that holds the member's keys for windows and co-signing, paired with the desktop program (OPEN-QUESTIONS Q7); (c) desktop only, with day-long rotation windows and on-chain fallback for sales — choice: (c), as Q16 (a), with the host-side wake interface built so a phone can follow; draft 1 recommended (b), but (b) puts one member's factory and channel keys on two devices and has no design for them: which device holds the channel state of record, how the two never sign two states at one commitment number, the nonce rules across devices (`spec/signing-round.md` 8), pairing, and what restore rules R1 to R8 and safety-rule C12 say (review M3); that is a SAFE project of its own, not estimated here — revisit when the owner revises Q16, and then design the companion (one signer of record, a state hand-off protocol, threat-model rows) before any estimate counts it.`
- `[DEVIATION] Phone push versus Q11's "nothing leaves the computer" — owner Q11 (row 236) for desktops; designer: phones woken by the host through LSPS5 (1242/2) — options: (a) no push on phones, the app only when opened; (b) push, opt-in per host, off by default; (c) push on by default — choice: (b), at the phone release, with the owner asked first; it is the owner's rule that a phone push breaks — revisit when the phone port is scheduled.`
- `[OPTIONS] Desktop wakes — designer silent (his notes target phones) — options: (a) none: a running desktop is already connected; (b) a wake service for sleeping computers — choice: (a); desktop keeps Q11 as decided — revisit never unless headless hosts ask (row 243).`
- `[OPTIONS] Push carrier — designer: Apple and Google services; LSPS5 is carrier-neutral — options: (a) APNs and FCM through a Gazpacho-run relay; (b) UnifiedPush or ntfy, user's choice of distributor; (c) both — choice: (c): iOS needs APNs; Android users can avoid Google — revisit if a single relay operator becomes a censor.`
- `[DEVIATION] What the relay learns — LSPS5: the delivery service checks the LSP's signature, so it learns the node id — options: (a) LSPS5 as written; (b) the blob encrypted to the phone, the phone checks signature and timestamp, the relay checks only the token and rate — choice: (b): the relay learns no host — revisit if a standard LSPS5 relay must be supported for other wallets.`
- `[OPTIONS] What the push says — LSPS5 methods name the reason; owner row 242: minimal text — options: (a) the LSPS5 method in the push; (b) nothing in the push, reasons fetched over BOLT 8 — choice: (b) — revisit if fetching reasons does not fit the platforms' budgets.`
- `[UNCLEAR] Rotation on a phone — designer: the host wakes the app for the signing session (1242/2); our rounds keep nonces in memory and can take minutes — options: (a) rotation only when the person opens the app in the window; (b) a foreground service during the window (Android); (c) a companion device of the member's (Q7) — choice: (a) plus reminders, (b) where the platform allows, (c) left to the owner — revisit after timing real rounds on phones.`
- `[OPTIONS] Locks for liquidity moves — designer 1143/7: lock client and leaf partner, fall back on chain — options: as the designer, with expiries; no locks, best effort — choice: as the designer, 60 s lock, 30 s WAKE_WAIT — revisit with measured wake times.`
- `[OPTIONS] A released payment's claim while the phone sleeps — PM-16: the member goes on chain by go_on_chain_by(h); the tower holds penalties only in 1.0.0 — options: (a) local alarm only; (b) the tower also holds the pre-signed HTLC-success with its anchor child — choice: (a) for now, fail closed by L7 and L9's limits; (b) after the threat model's EXP-12 shows no grief — revisit with EXP-12.`
- `[CRITICAL] Signing while locked — LADDERING 6.1: "A locked program signs nothing"; a woken phone must sign channel updates to receive — options: (a) channel keys usable while locked, within standing consents only (Q10); (b) receive only while unlocked — choice: (a) for channel updates and leaf co-signatures inside consent, never for spends to new destinations; mode B excluded — revisit if a phone's key store cannot limit use by purpose.`

## 11. Tests and signet proofs

| # | Scenario | Pass when |
|---|---|---|
| T-WK1 | Wake for a 30,000-sat payment; phone answers in 2 s | Member +30,000 to the satoshi; host 0 net (as `06-wider-lightning.md` R1) |
| T-WK2 | Wake dropped | Payer's payment cancelled; member and host balances unchanged |
| T-WK3 | Blob with a bad signature, a stale timestamp, a replayed token | Phone does nothing; no connection to the host |
| T-WK4 | Host wakes 100 times in an hour | Relay forwards at most its limit; phone acts at most once per reason |
| T-WK5 | Lock granted, phone killed | Lock expires; host falls back; buyer charged only the quoted fallback |
| T-WK6 | Host never wakes for any window, through E (simulator) | Member's payout at E pays its capacity to its payout script (txid and amount asserted); tower answered a revoked state in between |
| T-WK7 | Phone killed mid-round | Round aborts its items; no secret nonce reused; no partial signature twice |
| T-WK8 | Relay log after 100 wakes | Holds tokens and times only; no host id, no amounts (asserted by scanning the log) |

Regtest: a host, a relay, and an emulated phone process that sleeps and is woken; payments and a co-signature by wake, with a reorg in the middle.

Signet milestone: a phone build receives a signet payment while locked and woken, and a phone that is never woken is paid at E; every coin recovered and logged.

## 12. Dependencies

- The phone port itself (not designed; `docs/OPEN-QUESTIONS.md` Q3, Q7).
- `06-wider-lightning.md`: hold invoices give the host time to wake a phone.
- `02-liquidity-sales.md`: co-signatures and locks.
- `04-rotation-laddering.md`: windows, renewal, left-behind payouts.
- `09-host-notices.md`: notices delivered by wake; forcing notices (row 240).
- `spec/watchtower.md` (the tower, so safety needs no wake); `spec/exit.md` 4.4, 4.6; `spec/signing-round.md` S2.
- Owner: Q11 and rows 236, 241 to 243 (desktop rule); Q16 (a), desktop first (tentative), confirmed or revised (section 10, first line). Under Q16 (a) only the host-side parts of this file are in the real 1.0, and features 2 and 4 take their desktop fallbacks.

## 13. Effort estimate

Lanes: **FAST** for registration, relay and push; **SAFE** for a phone's unattended signing.

| Part | Builder-days |
|---|---|
| `spec/wake.md`, messages, terms, local API; one review (two for the signing parts) | 4 |
| Host: registration store, webhook sender, rate limits, `wake_reasons`, locks | 4 |
| Push relay (APNs, FCM, UnifiedPush), blind to hosts | 4 |
| Phone side: token, blob checks, reconnect, budgeted tasks | 5 (after a phone port exists) |
| Locked-signing rules on the phone (SAFE) and their review | 4 |
| Tests T-WK1 to T-WK8, regtest with an emulated phone | 4 |
| Signet proof on a real phone | 2 |
| **Total** | **about 27** for the whole design, not counting the phone port or companion, which is its own project. **In the real 1.0 under Q16 (a): about 10** (the spec's host-side parts 2, host 4, relay protocol and a stub relay 2, tests of the host side 2) [I] |
