# Payout fee help, hold alerts and payment protection: the design

**Lane: SAFE (design).** UX design, 2026-12-21, job `uxfee`; **changes, rounds 1 and 2** (jobs `fix353` and `fix353b`, section 15). Documents only: a design and a clickable mockup (`docs/ux/mockups/payout-fee-help.html`). No spec text, code or test changes here. It designs what the app may spend by itself (fee help, balance backing), the pay-now confirm and the attack alerts, so it is SAFE-lane design. Where the design needs a spec change, section 12 lists it as a proposal; each such change is a SAFE-lane PR of its own.

**Built on** the owner's payment-protection package (2026-12-21, register D-norefuse-pkg) and `docs/design-2026-12/NO-REFUSALS.md` (#359, branch `no-refusals`, head `53a2114c`; cited as NR x.y), with the owner's earlier decisions of 2026-12-07 and 2026-12-08 (minimal notification text by default). Where a string depends on an owner answer still open (A9, A10, A1b, the backing share), it is marked **[waits: A9]** and so on, with the recommended text first and the alternative after it (section 10.12).

**What it designs.** The owner wants to see three things before they are built:
- the wallet setting that decides how much Gazpacho may add in fees, by itself, to get a payout mined (the "fee help");
- what the person sees when a payout is slow: because fees are high (nobody's fault), or because someone is holding it up on purpose (an attack);
- **payment protection** (section 10): the one status line, what the person is told at join, the backing consent, the towers' states, a payment that is pending, the opt-ins and the host's terms.

The earlier test mockup was a page of sliders and a block-by-block simulator. This one is built around **the person's own payout, in sats**, and around the four questions a person asks when something goes wrong: what happened, is my money safe, what is the app doing, what can I do.

**Sources.**
- `spec/exit.md` 6.4a: the payout procedure; step 3 is rule (iv).
- `spec/local-api.md` 16.3a (the end-hold calls), 11.4 (`exit_payout_held`), 19 and 19.2 (the activity record and the absolute fee cap).
- `spec/journal.md` 9.1 (`payout_hold`, `0x0007002e`).
- The fee study, `docs/design-2026-12/PAYOUT-FEE-SETTING.md` on branch `fee-study`: the preset numbers and every "how often" figure below.
- `docs/ux/SLICE-1.5-2-UX.md`: the automation policy (section 1), the old-state screen SC-17, notifications UX-S7 and UX-D7.
- Interface concept H (branch `ux-concepts`, `docs/ux/concept-h-recommended.html`): the look, the attention tiers, the strip, and its preset pattern ("a preset shows every number it sets; change any number and it becomes Custom").

No `docs/ux-prior-art` folder exists on main or on any branch. The prior art used here is the fee study's section 7 (LND, Core Lightning, Phoenix, Breez, Mutiny).

**Owner decisions designed in.**
1. A hold on a payout, like every known attack, is **always detected** and produces **both a log entry and an alert** to the person.
2. The fee help is a **wallet setting** with **presets and advanced limits**. Off means one try, then ask. **No automatic outbidding of a hold.** Raises happen **only while the wallet runs**.
3. **Minimal notification text by default** (2026-12-08): a locked screen shows one neutral line; descriptive text is an opt-in (3.3).
4. **Gold for an attack that cannot take money, red only for money at risk** (2026-12-21, the package's UX rule), never told apart by colour alone (3.2).
5. **The payment-protection package** (2026-12-21): accept every payment; balance backing on by default, capped at min(payment, 50,000, a share of the balance), consent once at join, can be turned off; the host goes first; one pending payment at a time; two towers, one of the two enough; detect, log, alert; a plain disclosure at join; the opt-ins (section 10).

**Wording rule.** What is left below a protection level is an **economic floor: capped, disclosed**; a residual that rests on the phone being online is **device-dependent: capped, disclosed** (NR, "Wording rule"). The screens never cover either with a blanket "safe", and never ask the person to rely on another party: they say what the wallet enforces and what it does not.

## Contents

0. The short answer
1. The two situations, in plain words
2. The setting
3. One alert pattern for every known attack
4. When fees are high (not an attack)
5. When someone holds a payout up (an attack)
6. False alarms
7. The log
8. Edge cases
9. The same pattern for the other known attacks
10. Payment protection
11. The screen list (the mockup)
12. What building it needs (proposed spec edits, not made here)
13. Decisions
14. Questions for the owner
15. Changes, rounds 1 and 2

---

## 0. The short answer

- **Where it lives:** Settings, Wallet, beside the routing limit and the automatic-spend cap. It reads in one line: **"Fee help for payouts: Normal · at most 10,000 sats on your 100,000-sat payout"**. Each factory's card repeats it under "What the app will do by itself".
- **Tapping it** opens a sheet with four choices: Off, Low, Normal and High. Each states two things about *your* largest payout: **how soon it usually goes through**, and **the most it can ever cost you in sats**. The typical cost is shown in small print. "Set my own limits" at the bottom opens the advanced limits, which the person never needs to see.
- **Two kinds of alert, which never look alike:**
  - **"Waiting for lower fees"** is calm. Nobody did anything wrong. It is shown on Home and the factory only, and a notification is sent only when the app is asking a question.
  - **"Someone is holding up your payout"** is a security alert. It is always detected, always logged and always notified (neutral text on a locked screen). It stays in the strip on every screen until it ends, marked with the word **"Safe"** and a shield, and its first line after the headline is always **"Your payout is safe."** If a payment is pending at the same time, the status line says so beside it (10.2).
- **The hold screen** offers two choices, with the free one first: **"Wait: free"** (until fees fall, with no number of days) or **"Pay Y sats now"** (the exact amount). Gazpacho will not pay more than a quarter of the payout. The app never pays a holder by itself.
- **The log:** every hold, every change in a hold, the person's choice and its end are entries under a new **Security** filter in Activity. They contain txids, amounts, rates and server names, and never a secret.
- **One shared pattern** covers every known attack: a payout held up, an out-of-date close by the host, a transaction pushed out again and again, servers that disagree, and a payment the host does not settle. Every one has the same four lines, the same placement, the same log and the same "resolved" message.
- **Payment protection** (section 10) adds one status line on Home ("Protected", "Building protection" or "1 payment pending"), a join disclosure and backing consent in plain words, the towers' states, the opt-ins and the host's terms.

---

## 1. The two situations, in plain words

At the end date your share of a factory is paid to you by a **payout**: a transaction signed in advance. Your host pre-paid a small fee on it (R, by default 2 sat/vB). There is no deadline after the end date. A late payout costs you **time, never your balance**.

**Situation A: fees are high.** Many people are paying fees above what your payout carries, so miners take theirs first. Gazpacho can add a fee from the payout itself to jump the queue. The fee help decides how much it may add without asking you. Nobody is attacking you.

**Situation B: someone is holding your payout up.** Someone sends a transaction that sits in the way of yours. Either it competes for the same coins (the host's next tree transaction, or its own version of your channel), or it hangs off your payout at a low fee so that yours cannot be replaced cheaply. Holding costs them little or nothing until fees fall. They cannot take the payout: when the hold ends you are paid it, less a normal fee at that time. (A payment still pending when the host closes is a separate case, with its own protection: 8.5 and section 10.) Gazpacho **never** outbids a holder by itself (owner decision 2). You choose: wait for free, or pay to end it now.

Everything in this design comes from keeping these two apart. A person who sees red alerts for ordinary high fees learns to ignore red alerts.

---

## 2. The setting

### 2.1 Where it lives, and how it reads

**Settings, Wallet, "Spending by the app"**, headed "What Gazpacho may spend by itself, without asking you first", a group of five lines:

| Line | Reads, by default |
|---|---|
| Routing limit (exists in concept H) | Most I pay to route one payment: 0.5% |
| Automatic-spend cap (`local-api.md` 19.2, exists) | Most the app spends by itself at once: 10,000 sats |
| **Fee help for payouts (new)** | **Normal · at most 10,000 sats on your 100,000-sat payout** |
| **Balance backing (new, NR 3.1)** | **On · at most the payment, 50,000 sats, half your balance.** Change |
| **Coin reserve (new, NR 5.3)** | **Off (optional).** Set up |

Balance backing spends from the balance by itself, so it belongs in this list (10.4); it is not judged by the automatic-spend cap, because its consent at join is its own, standing approval with its own limit (NR 3.1, Q10). The "half" is the recommended share **[waits: the backing share, D-norefuse-5]**; the alternatives read "a quarter of your balance" or "your whole balance". The card below the group, "On-chain coins", reads: "**None needed for payouts.** Optional: a coin reserve protects payments sooner. Set up" (10.8).

The second half of the line is computed from the person's largest payout. With no factory it reads "Normal · at most 10% of a payout, never over 10,000 sats". Normal's sat limit is the automatic-spend cap's default, 10,000 (owner, 2026-12-21; it was 12,000), so Normal's card no longer carries the "asks you first" note; only High, or Custom limits above the cap, show it (D-uxfee-4). The cap still judges the whole package (19.2: the payout's pre-paid fee plus the child), so a Normal bid at the full 10,000 is asked about, by its own question (4.2), not by a card note (D-uxfee-20).

The same fact appears, read only, in two more places:
- **The factory card's "What the app will do by itself"** (automation policy 1.4): "From the end date (about Sat 9 Jan): pay out your 100,000 sats. If fees are high, add up to 10,000 sats from the payout (Fee help: Normal). Change".
- **The join screen** (SC-13), one line under the exit cost: "Your fee help (Normal) may add up to 10,000 sats to this payout if fees are high."

**D-uxfee-1.**

### 2.2 What tapping it shows: the fee help sheet

A title, one sentence, four cards and a footer.

> **Fee help for payouts**
> When a payout is slow because fees are high, Gazpacho can add a fee from the payout to get it through sooner. Choose how much it may add without asking you.

Each card names the preset and makes **two promises about this person's payout**, then the small print:

| Preset | Headline promise (100,000-sat payout) | Small print |
|---|---|---|
| **Off** | "Never adds a fee. One try, then asks you." | "Usually through within an hour 5 times in 10; within a day 6 in 10. If not, Gazpacho asks you what to do." |
| **Low** | "Usually within a day. At most **4,452 sats**." | "Waits about an hour before adding anything. Usually adds about 900. Within a day 9 times in 10." |
| **Normal** (recommended) | "Usually within an hour. At most **10,000 sats**." | "Waits about 30 minutes before adding anything. Usually adds about 1,200. Within an hour 96 times in 100." |
| **High** | "Almost always within an hour. At most **25,000 sats**." | "Waits about 20 minutes. Usually adds about 1,200. Within an hour 99 times in 100." |

The rules behind the wording:
- **"At most" is the real worst case on this payout**: the lowest of the preset's share, its sat limit and the fee at its rate ceiling. It is never a percentage alone. The percentage appears only in the advanced limits.
- **"Usually" is the typical extra fee** among payouts that paid one (the fee study's median). Most payouts pay nothing: at R = 2 sat/vB, 4 in 10 need no extra fee within a day.
- **Times are "N in 10 (or 100) payouts like yours"**, from the fee study's 2024–2026 replay. A "More about these numbers" link opens the harder years since 2017 ("in the worst years, 3 in 4 within an hour on Normal"). It also states the limits of the model: no attacker, and short spikes averaged away. **D-uxfee-3.**
- **Several payouts.** With more than one factory, the sheet shows the largest payout. A "Your payouts" line under the cards lists each payout with its "at most" for the selected preset. One setting covers them all (owner decision 2). Per-factory overrides are not offered. **D-uxfee-2.**
- **The automatic-spend cap still applies** (19.2). When a preset's "at most" is above the cap, the card says so in its own words: "High may add up to 25,000 sats, but your automatic-spend cap is 10,000. Above 10,000 Gazpacho asks you first. Change the cap". The app never raises the cap because a preset was chosen (automation policy 1.6: raising a ceiling is never automatic). **D-uxfee-4.**

The footer states three fixed facts. They are statements, not switches:
- "**Fee help works only while Gazpacho is running.** If it is closed at the end date, one of your towers sends the payout with the fee your host pre-paid, and fee help starts when you open Gazpacho." (Two towers; one is enough. With both towers down the payout waits for the phone: it goes out when you next open Gazpacho, 8.1.)
- "**Fee help never pays someone who is holding up your payout.** That is always your choice."
- "**What it adds comes out of that payout**, never from your other money."

The chosen preset is saved at once (kind B, a setting change). It writes a `settings_changed` entry that names the old and new preset and the numbers each sets.

### 2.3 Advanced: "Set my own limits"

A link at the bottom of the sheet, never on the main settings page. It opens the four numbers every preset sets, filled with the current preset's values, as concept H's conditions page does ("change any number and the preset becomes Custom"):

| Row | Reads | Bound (fixed) |
|---|---|---|
| Share | Never more than **10** % of a payout | 1 to 25 (rule iv's 25% is the ceiling, `exit.md` 6.4a) |
| Sat limit | Never more than **10,000** sats on one payout | 1 and up; the automatic-spend cap still asks above its value |
| Rate ceiling | Stop adding when fees pass **50** sat/vB (shown in Details as the fee rate) | 2 and up |
| Wait | Wait **3** blocks (about 30 minutes) before adding anything | 1 to 144 |

Under the form a live line restates the result for this person: "**On your 100,000-sat payout: at most 10,000 sats. Your share binds first.**" The person can see which number is doing the work, without any simulator. "Back to a preset" restores the four numbers of a named preset. Values outside their bounds cannot be typed: the field stops at the bound and says why ("25% is the most Gazpacho will ever add by itself"). **D-uxfee-5.**

### 2.4 What each preset does, step by step (for the build)

Under a preset (share p, sat limit S, ceiling c, wait N), as in the fee study section 1:
1. At the end date the payout goes out with its anchor-only child (fixed at signing, FC-0). The wallet or one of the two towers sends it.
2. **Off:** nothing more. After N_off = 3 blocks unconfirmed, the wallet asks (4.3).
3. **Low, Normal, High, Custom:** after N blocks unconfirmed, the wallet bids min(o(min(r, c)), p·A, S). It repeats every N blocks while unconfirmed, never below the highest it has signed (H, option (a) of D-solospec-13 while that question is open). If it is at its limit and still unconfirmed after N more blocks, it says "waiting at your limit" (4.2).
4. **A live hold stops automatic raises** (owner decision 2). Section 12, item S1, names the spec edit this needs.
5. Raises happen only while the wallet runs, so the tower and the locked watcher never raise.

---

## 3. One alert pattern for every known attack

### 3.1 The pattern

Every known attack (section 9 lists them) produces the same four things, in the same order, written in the same journal batch as the record of its detection:

1. **A log entry** in Activity, under the **Security** filter (section 7), with a saved copy that never changes.
2. **An attention item** at the tier the spec gives it. For an attack this is `at_risk`: it stays in the strip on every screen until it ends.
3. **A notification**, if the person allowed notifications. By default its text is neutral (3.3).
4. **A detail screen built on four lines**, always in this order:
   - **What happened**, in one sentence, naming the likely culprit only as far as the evidence goes.
   - **Your money**: what is safe, named exactly ("Your payout is safe"), or what is at risk, with the amount and the deadline. Never a blanket "your balance is safe": a payment pending at the same time may be protected only by its own value (10.2), and the status line beside it says so.
   - **What Gazpacho is doing by itself**, or "Nothing: it waits for you".
   - **What you can do**: the choices, the free one first, each with its exact cost.

   A folded "Details" section below them holds the evidence: the txids, the servers that agreed, the rates and the heights.

When the attack ends, there are three more:
5. **A "resolved" message** (tier `heads_up`, told once): what ended it, what it cost the attacker if known, and what it cost the person.
6. **A closing log entry.**
7. **A notification**, if the start was notified.

### 3.2 Colour, icon, word and placement

Every tier is told apart by **an icon and a first word**, not by colour alone. Gold (#b7791f) against red (#c8321f) is only 1.47:1, so a person with red-green colour blindness must be able to read the difference.

| What | Tier (spec) | Colour | Icon · first word | Where |
|---|---|---|---|---|
| Money at risk with a deadline (an out-of-date close not yet answered and confirmed; `payment_at_risk`) | `at_risk` | **tomato** (red) | warning triangle · **"At risk:"** | strip on every screen |
| Attack, payout or balance safe (a hold; an out-of-date close answered and confirmed; repeated push-outs) | `at_risk` until it ends, or until seen | **gold** | shield · **"Safe:"** | strip on every screen |
| A payment pending (released, not yet settled by the host, past the grace) | `important` | **blue** | clock · **"Pending:"** | the status line (10.2) |
| Something to decide, no attack (waiting for fees: Off asking, or at the limit) | `important` (proposed code, 12) | **blue** | clock · **"Waiting:"** | Home and the factory card |
| Resolved, or one server alone reports something | `heads_up` | green or grey | tick · **"Done:"**, or circle-i · **"Note:"** | Home, told once |
| Everything | `record` | none | per entry | Activity |

Red is used **only while money is at risk**: once an answer confirms, the item and its Activity entry switch to the gold shield, or the green tick (L3 of the review). Concept H draws every `at_risk` item in tomato. This design keeps the tier, because a hold must stay visible on every screen until it ends. It draws an attack that cannot take money in **gold**, and keeps tomato for "money at risk" (owner, 2026-12-21: the package's red/gold rule). Otherwise a calm sentence sits in an alarm colour, and the next real alarm is weaker. **D-uxfee-6.**

### 3.3 Notifications

**Neutral by default** (owner, 2026-12-08: minimal notification text; the package: neutral lock-screen text). A notification can show on a locked screen, so by default it names no event, amount, address, factory or host, and creates no urgency a phishing message could copy:

| Event | Notification, default | With "Show details in notifications" on (opt-in, off by default) |
|---|---|---|
| A hold starts | "Gazpacho: there is an update for you." | "Gazpacho: a payout is held up. Your payout is safe. Open Gazpacho to choose." |
| A hold changes so that the person must decide again (the holder raised its fee past the amount the person confirmed; ending it became possible after being impossible) | same | "Gazpacho: a held payout needs your choice again." |
| A hold ends | same | "Gazpacho: your held payout came through." |
| Off asks, or fee help waits at its limit for the first time | same | "Gazpacho: a payout is waiting for lower fees." |
| Your host closed with an out-of-date balance | same | "Gazpacho: your host tried to close your channel with an out-of-date balance. Gazpacho is answering it." |
| `payment_at_risk` (10.6) | same | "Gazpacho: a payment you received is not settled yet. Open Gazpacho." |
| `towers_down` (10.5) | same | "Gazpacho: your towers are not answering." |
| One server alone reports a hold; a fee raise; a payout through with no problem; `payment_unsettled` alone; one tower of two not answering | none | none |

The opt-in lives in **Settings, Notifications**, off by default, and its screen shows the descriptive texts above beside the default, with the line: "Anyone who sees your locked phone can read these." No text says "now" or "urgent"; the app, once open, says what to do. **D-uxfee-7, D-uxfee-21.**

**No repeats while nothing changes.** There is one notification at the start, one at each change that needs a new answer, and one at the end. The strip carries the item in between. A daily reminder would teach the person that the alert is noise, and waiting costs nothing. **D-uxfee-7.**

---

## 4. When fees are high (not an attack)

This is the payout's own detail screen, reached from the Home card "Your payout" or from the factory. Its states:

### 4.1 W1: fee help is working (Low, Normal, High)

> **Your payout is on its way**
> 100,000 sats · sent about 40 minutes ago
> Fees are higher than the fee your host pre-paid, so Gazpacho added **2,572 sats** from the payout (Fee help: Normal). It should go through in the next few blocks.
> You will receive about **97,428 sats**.

Tier `record` (no item, no notification), plus an Activity entry `fee_bumped` (exists, 19.2). **Plain language:** main lines speak in sats and time; the fee rate (sat/vB) and the block height appear only in Details, on every screen of this design.

### 4.2 W2: waiting at the limit

> **Your payout is waiting for lower fees**
> Fees are about **30 times** what your payout carries now. Your fee help (Normal) stops at **10,000 sats**, which is enough once fees fall by about a third.
> Nobody is doing anything wrong, and your payout is safe. It goes through by itself when fees fall that far.
> **Wait: free** · **Pay 13,852 sats now** · Change fee help

Tier `important`, blue, on Home and the factory. One notification the first time the payout reaches this state (3.3). "Pay now" opens the same confirm as a hold (5.5), with the plain text "This replaces Gazpacho's last try (10,000 sats)". **This needs an API call that does not exist** (12, item S3).

### 4.3 W3: Off, one try done, asking

> **Your payout is waiting: what would you like to do?**
> Gazpacho sent your payout once, with the fee your host pre-paid. Fees are about 6 times that now, so it is waiting.
> - **Wait: free.** It goes through by itself when fees fall back to the pre-paid level. From past fees, payouts like this went through within a day 6 times in 10, and within a week 7 in 10.
> - **Pay 2,572 sats now** from the payout. It should go through within a few blocks.
> - **Turn on fee help (Normal)** for this and later payouts: at most 10,000 sats.

Same tier and notification as W2. A time estimate is allowed here, unlike under a hold: it is a statement about market fees, which history describes. A hold depends on what the holder does, which history cannot tell.

### 4.4 W4: above a quarter of the payout

> Fees are so high that even a quarter of this payout (25,000 sats) would not get it through now. Gazpacho waits, at no cost to your payout.

"Pay now" is not offered. That is the 25% rule, `exit.md` 6.4a, the second bullet of step 3.

### 4.5 The end

"**Your payout came through.** 97,428 sats arrived at 11:02. Gazpacho added 2,572 sats in fees." Tier `heads_up` (as `paid_at_end_date`, which exists).

---

## 5. When someone holds a payout up (an attack)

### 5.1 Detection

Detection is always on: no setting turns it off (owner decision 1). A hold is **live** when, at the tip, **at least two of the wallet's own fee servers report the same conflicting transaction** (6.4a step 3). There are two kinds:
- a **competitor**: a spend of the same coins (the host's next tree transaction, or at the channel output the host's commitment);
- an **occupant**: a child on the payout whose package does not get it mined at r, or any conflict that stays unmined for 2 blocks (the spec's "stuck rule"; that name stays in spec-facing text only, never on a screen).

At that moment, in one batch: `payout_hold` is first written (journal 9.1), the Activity entry `payout_held` is made (7), the item `exit_payout_held` (at_risk) is raised, and automatic raises on that payout stop. Then the notification goes out.

### 5.2 The strip, on every screen

> 🛡 **Safe:** Someone is holding up your payout. Your payout is safe. · See choices

Gold, with the shield and the word "Safe:" (3.2). With several payouts held: "Safe: Someone is holding up 2 payouts. Your payouts are safe." If a payment is pending at the same time, the status line (10.2) shows "1 payment pending" beside the strip; the strip never says "balance". The words "attack" and "stolen" do not appear here. The detail screen says what is going on, and "attack" stays in Activity's filter name only. **D-uxfee-8.**

### 5.3 The detail screen

> **Someone is holding up your payout**
> Your 100,000-sat payout from Tomato Garden's factory is waiting behind a transaction someone sent on purpose.
>
> **Your payout is safe.** Nobody can take it. When the hold ends you get your payout, less a normal fee at that time.
>
> **Gazpacho is not paying the holder.** It keeps your payout ready and watches every block.
>
> **Your choices**
> - **Wait: free.** Held until fees fall to about **a quarter of today's**. That may take hours or weeks: nobody can say. You would get about **99,543 sats**.
> - **Pay 13,778 sats now** to end the hold. You would get **86,222 sats**. This is about 5 times a normal fee (2,572).
>
> ▸ Who is holding it, and what it costs them
> ▸ Details

**"Who is holding it"**, worded by what the evidence shows (D-uxfee-9):

| Contest | Wording |
|---|---|
| Competitor at the channel output: the host's commitment | "**Your host** sent its own version of your channel, at a low fee, in the way of your payout." Only the host can send its commitment. |
| Competitor at a tree output: the next tree transaction | "**Most likely your host.** A transaction from your factory's tree is in the way. Any member of the factory could send it, but it helps nobody except someone who wants your payout delayed." |
| Occupant | "**We can't tell who.** Someone attached a low-fee transaction to your payout. Anyone who saw your payout can do this, your host included." |
| Not going through (an adequate-looking conflict, unmined for 2 blocks; the spec's "stuck" contest) | "**We can't tell who.** A transaction in the way of your payout has not gone through for 2 blocks (about 20 minutes), although its fee looks high enough." |

**"What it costs them"**: "Holding costs them nothing while their transaction waits. When fees fall to about a quarter of today's it is mined, and they pay its fee, about 3,500 sats. Your payout then goes through." For a competitor that confirms, it adds what happens next (5.8).

**"Details"**: the payout txid; the conflicting txid(s); "Reported by **2 of your 3 servers**: Blockstream-style server A, server B" (names as configured); Z; Y as each server values it ("Y is the second highest"); the automatic most already signed (H); the highest amount confirmed by the person; since block N.

**Variants:**
- **Y above a quarter of the payout:** "Ending it now would cost **28,949 sats**, more than a quarter of this payout (25,000). Gazpacho won't spend that much on one payout. Waiting costs you nothing." The pay button is absent.
- **Fewer than two fee servers answered (Y unknown):** "Gazpacho can't work out the exact cost right now: fewer than two of your fee servers answered. You can wait, or choose an amount up to 25,000 sats yourself." The amount field is plain, with the limit shown. Waiting is still first.
- **The holder raised its pin above the amount you confirmed:** a gold box at the top: "The holder raised their fee after your 13,778-sat fee. To end the hold now costs **19,600**. Your earlier fee may still be mined instead." The choices follow. This is the only case that re-notifies during a hold.

### 5.4 If the person does nothing

The hold continues. Nothing is spent. The strip stays on every screen. When fees fall to about Z, the holder's transaction is mined or dropped and the payout goes through (5.7). No reminder repeats (D-uxfee-7). Activity shows the hold as "ongoing since block N". If the wallet is closed, the towers keep the payout in the mempools (one of the two is enough) (it rebroadcasts the pre-signed transactions), and the person sees the current state when they next open Gazpacho.

### 5.5 Paying now: the confirm

> **Pay 13,778 sats to end the hold?**
> From your 100,000-sat payout. You would receive **86,222 sats**.
> - This may prove unnecessary if the holder gives up soon.
> - An earlier fee try of Gazpacho's may be mined instead; then this fee is not paid.
> - If the holder raises their fee again, Gazpacho asks you again. It never pays more by itself.
>
> Passphrase [________]
> **Pay 13,778 sats** · Keep waiting

This is kind A (4.8): the exact amount is on the button, then the passphrase. The preview expires at the next block. If the new block changes Y, the screen refreshes and says "The cost changed to 14,010 sats with the new block". It never confirms a stale number. Errors are in plain words: `not_held` → "The hold just ended by itself. Nothing was spent."; `preview_expired` → the refresh above.

### 5.6 After paying

> **Fee sent: 13,778 sats to end the hold.** Waiting for the next block.

("Fee", never "payment", for what the person pays to end a hold: "payment" is kept for incoming payments, which the status line counts.)

The strip stays gold until the payout confirms, reading "Ending the hold: waiting for a block". An Activity entry `hold_paid` is written (who_decided `you`) in the batch with `exit_spend` (`what` 5).

### 5.7 How it ends: the "resolved" message

| Ending | Message (tier `heads_up`, told once; notification as 3.3) |
|---|---|
| Payout confirmed after waiting | "**Your payout came through.** 99,543 sats arrived on Sat 9 Jan at 13:40. Someone held it up for 2 days 3 hours; it cost you nothing extra." |
| Payout confirmed after paying | "**Your payout came through.** 86,222 sats arrived at 10:52. You paid a 13,778-sat fee to end a hold that started on Thu 7 Jan at 10:31." |
| A tree competitor confirmed | "**The hold ended: your host's transaction was mined instead.** Gazpacho now pays you out by another route. Nothing is lost; it may take a little longer." The flow continues one level down, under the same fee help and the same detection. |
| The host's commitment confirmed, **no payment pending** | "**The hold ended: your host closed your channel instead.** You received 99,100 sats from its close, after its fee." (b, `gz_xe_set_owed`; until b is known: "You received what that close pays you. Gazpacho is checking the amount.") |
| The host's commitment confirmed, **a payment pending** | As above, then: "A payment of 20,000 sats was not settled when your host closed. Gazpacho is claiming it. If fees stay high, part of your balance may pay the claim fee: at most 20,000 sats (your backing limit)." The status line reads "1 payment pending" until the claim confirms or ends (8.5, 10.6). |
| The conflict vanished and the payout waits only for fees | the hold item clears with "The hold ended. Your payout is now waiting only for fees", and the fee-wait states of section 4 take over |

The ending writes the entry `payout_hold_ended` with the outcome, the duration and what each side paid where known.

### 5.8 What the person never sees

- No countdown in days for a hold (16.3a: "never names a number of days").
- No button that pays the holder without the exact amount on it.
- No "pay all": with several holds, each payout has its own confirm (8.4).

---

## 6. False alarms

**One server alone reports a conflict.** The spec makes this no hold: no item, no Y, no payment possible (6.4a, N-M1). Owner decision 1 still asks that it is never silent. So:
- an Activity entry `payout_hold_unconfirmed` (Security filter): "Server C reported a transaction in the way of your payout. Your other 2 servers don't see it. Gazpacho is not acting on it.";
- a `heads_up` line on the factory card, told once, grey, with no pay button: "One of your servers reports a hold that the others don't see. If a second server confirms it, you'll be told.";
- no notification.

**One server keeps doing it.** After the same server has been alone 3 times across different tips or payouts, a `recommended` item says: "Server C often reports things your other servers don't see. It may be wrong. Consider replacing it." It links to Settings, Connections. This is a hint about the server list, never about the host. **D-uxfee-10.**

**Two servers lie together.** The wallet cannot tell. The damage is bounded: nothing is ever paid automatically against a hold, and a payment needs the person's exact confirm, at most 25% of the payout. The Details always say which servers agreed and how many were asked ("2 of 3"), so a person whose two servers share an operator can see it. The wallet already requires servers of different operators for pushing (5.4 rule 1).

**Servers that hide a conflict.** No hold is shown, and the payout simply does not confirm though fees look low enough. After the spec's stuck rule (2 blocks) this is reported (with two servers) as a hold, worded "has not gone through for 2 blocks". Before that it is the fee-wait screen. The doc does not claim more.

---

## 7. The log

### 7.1 Where

**Activity**, with a new filter **Security** beside All / Payments / By the app. There is **no "Refusals" filter**: Gazpacho accepts every payment (NR-1; under A9 (b) except the band of OA-1), and a permanent chip would say refusals are a normal outcome. A chip **"Returned to payer"** appears only while such an entry exists (strict mode, capacity, a stalled channel, towers down, or the host's own terms; under A9 (b) also a payment above what can be protected), and each entry says why (NR 2.8; 10.10). Security holds every entry of the known attacks (section 9) and of server disagreements. The Home card "What the app will do by itself" links to it ("Security: 1 hold this month"). **D-uxfee-11.**

### 7.2 What each hold entry records

| Entry (`kind`, proposed) | When | `who_decided` | Fields (params; the saved copy never changes) |
|---|---|---|---|
| `payout_held` | a hold first becomes live | `the_app` | time; tip height; factory; payout txid and kind (`tree`, `channel`, `distribution`); contest (`competitor`, `occupant`, `stuck`); conflicting txid(s); holder's package rate (Z, sat/vB); Y as computed (or null) and the 25% limit; servers asked and the servers that agreed (names, count "2 of 3"); H at that moment |
| `payout_hold_changed` | Z raised, or Y crossed the 25% limit either way | `the_app` | as above, the new values beside the old |
| `hold_paid` | the person confirmed | `you` | the amount confirmed; the child's txid; the preview's Y and servers; the `request_id`; at risk the payout's member output. Written in the batch with `exit_spend` (`what` 5) and `payout_hold` field 12 |
| `payout_hold_ended` | the payout confirmed buried, a competitor confirmed, or the conflict vanished | `the_chain` | outcome; duration in blocks and time; what the person paid (0 or the confirmed amount); what the holder paid when known (its mined fee); what the person received |
| `payout_hold_unconfirmed` | one server alone reports a conflict | `the_app` | the server; the txid it named; the servers that did not see it |
| `payout_waiting` (not Security) | W2 or W3 begins | `the_app` | the preset; the limit; r; o(r) |

An entry is written only when something changes, never per block. A restart writes nothing new (as 19.2's rule).

**What the log never contains:** keys, the 24 words, the passphrase, signatures, preimages, the payout script's secret parts, server credentials, or anything that lets a reader spend. Txids, amounts, rates, heights and server names are recorded. They are not secrets, but they are private, so an exported log carries them only by the person's choice (it is part of the wallet's data, as Activity is today). **D-uxfee-12.**

### 7.3 How the person sees it

The list row reads: "🛡 Payout held up · Tomato Garden · since Thu 7 Jan 10:31 · ongoing" (later: "· ended after 2 days, cost you nothing"). Tapping it opens the entry with its four lines, frozen as they were, and the Details. A hold with several entries (seen, changed, paid, ended) is shown as one row with a short timeline, like a payment's steps.

---

## 8. Edge cases

### 8.1 The wallet is offline at the end date

- One of the two towers (or the locked watcher) publishes the payout with its pre-signed anchor-only child. Neither raises fees: raises happen only while the wallet runs (owner decision 2). Neither can reach the person, since there is no push channel to a phone yet (UX-D7).
- **On the next open**, the "While Gazpacho was closed" summary (SC-16) leads with the payout: "One of your towers sent your payout at the end date (Sat 9 Jan, 18:02)." Then comes whichever is true:
  - it confirmed ("97,900 sats arrived in block …");
  - it waits for fees (W2 or W3, and fee help starts now);
  - it is held. The full hold alert is raised at that moment, with the notification. The log entry says "first seen when you opened Gazpacho on Mon 11 Jan, 08:14; the servers' view cannot say when it began". The holder's txid, Z and Y are as of now.
- **Both towers down** at the end date and the phone closed: nobody sends the payout until the phone opens. It is not lost (there is no deadline after the end date, section 1); it waits. On the next open the summary says: "Your towers were not answering at the end date, so your payout waited for this phone. Gazpacho sent it just now." **[waits: A10]** only for the towers-down alert wording of 10.5, not for this line.
- A locked watcher that sees a conflict writes its entry `written_while_locked` ("Reported while locked, not yet checked", automation policy 1.3), and the wallet confirms it against two servers at unlock.

### 8.2 A coinless member

Every extra fee in this design comes **out of the payout**, never from on-chain coins, so a member with no coin of their own uses fee help and "pay now" exactly as anyone else does. The screens say "from the payout" every time. What a coinless member who is away can suffer is the free hold (6.4a, "What a coinless person who is away can still suffer"). It is said once, at joining, **inside the one join disclosure** (10.3, its last line: "If someone holds up your payout while you're away, it can wait until fees fall. It is not lost."), not as a separate line, and once on the hold screen's "What it costs them" fold. Paying a hold from an outside coin or the opt-in reserve (#295 4.3d) is not in 16.3a. It is offered here as [OPTIONS] for later. **D-uxfee-13.**

### 8.3 A payout above the 25% reach

There are two cases, both stated in sats:
- **Fee wait** (W4): "Even a quarter of this payout (25,000 sats) wouldn't get it through at today's fees. It waits for fees to fall, at no cost to your payout."
- **Hold, Y above 25%:** "Ending it now would cost 28,949 sats, more than a quarter of this payout. Waiting costs you nothing." The hold alert stays as it is, with no pay button. If later blocks bring Y under the limit, the item changes and notifies once ("can be ended now for 21,300").

For a *small* payout the 25% bind comes early (a 20,000-sat payout can never pay more than 5,000). The fee help sheet already shows this in sats, so the person is not surprised later.

### 8.4 Several payouts at once

Several factories, or two levels of one path:
- **One strip line with a count**: "Safe: Someone is holding up 2 payouts. Your payouts are safe."
- **A list screen** ("Held payouts"), one row per payout: factory, amount, kind of hold, "wait: free" or "pay Y". Each row opens its own detail and its own confirm. There is no "pay all": each confirm is an exact amount on one payout (16.3a takes one `payout_txid`). Summing several Ys under one passphrase hides what each one buys. **D-uxfee-14.**
- **One notification** for holds that start within the same block. Later starts each notify.
- **Fee waits** are grouped the same way on Home ("2 payouts waiting for lower fees").

### 8.5 The host's commitment as a competitor that pays the member b

The case is 6.4a N-L4: at the channel output, the host's commitment pays the member b. Once b is known and b ≥ (the channel payout's member output − o(r)), the wallet does not bid against it and lets it confirm. **The host goes first** (the package, D): the wallet never asks the person to close the channel themselves and never suggests it; it waits for the host's close and answers it.

**It splits on whether a payment is pending** (a payment released to the host and not yet settled, NR-2). Round 0 said "Nothing to do. Gazpacho lets it go through and spends nothing" in every case. That is withdrawn: with backing on by default, the claim ladder can spend from the balance exactly when the host closes while a payment is pending (NR 3.1, 3.2 G-2).

**No payment pending (D-uxfee-15):** this is **not shown as an attack while it is moving**, but it is never silent:
- it gets an Activity entry `host_close_instead` (Security filter, because it is a conflict on a payout, and owner decision 1 wants every conflict on record);
- it gets a `heads_up` line, told once, green tick and the word "Note:", with no notification: "Your host is closing your channel instead of your payout going through. It pays you 99,100 sats, about what your payout would. Gazpacho lets it go through.";
- **it escalates to the full hold alert** if that commitment stays unmined for 2 blocks with two servers reporting it (the spec's stuck rule). A host that sends a fair close and then leaves it waiting at a low fee *is* holding the payout. The hold screen then says: "Your host's own close would pay you 99,100 sats, but it has not gone through for 2 blocks: its fee is too low." The choices are as usual.

**A payment pending:**
- the status line reads **"1 payment pending"** (10.2), and the line is blue with the clock and the word "Pending:";
- the line reads: "**Your host closed the channel while a payment of 20,000 sats was not settled. Gazpacho is claiming it.** If fees stay high, part of your balance may pay the claim fee: at most 20,000 sats (your backing limit)." The figure is the backing limit for that payment, min(payment, 50,000, half the balance) **[waits: the backing share]**; with backing off it reads "Your balance is not used: backing is off.";
- if `payment_at_risk` is raised (10.6) the line links to it and turns red with the warning icon and "At risk:";
- every claim broadcast is logged, and a broadcast that used the balance is logged with what it paid and the fee level it cleared (NR 2.8);
- when the claim confirms: green tick, "Done: you received the 20,000-sat payment. Your balance paid 0 sats of its fee." (or the amount paid); if it is lost: "The 20,000-sat payment could not be claimed: fees stayed above what it could pay. Your balance paid 0 sats." (backing never pays for a claim that cannot clear, NR 3.2 G-1).

**A payment pending while the host's commitment is in the way, unconfirmed** (H3b): shown as a hold, as above, with the status line "1 payment pending" beside the gold strip and line 2: "**Your payout is safe.** If the host's version is mined you get 99,100 sats from it, and Gazpacho claims the 20,000-sat payment; your balance may help pay the claim's fee, at most 20,000 sats. If yours is mined, your payout." **"Pay now" is not offered** while a payment is pending; "Wait: free" is, and a grey line says "Paying to end this hold is offered again once the payment settles." Neither `exit.md` 6.4a nor NR says what replacing the host's commitment with the payout does to the pending payment's claim, and a screen must not offer a spend whose effect on the payment it cannot state. **D-uxfee-29.**

Why: with nothing pending the person loses nothing, the host's commitment is how a channel normally closes on chain, and an alarm there would teach people to ignore alarms. A waiting one is a hold in effect, so it gets the hold's treatment. With a payment pending, the package says detect, log, alert, and the balance can be spent, so the screen says so and names the limit. Until b is known, the commitment is treated as any competitor (6.4a: "until b is told it bids as above") and shown as a hold. The wording names the host, because only the host can send it.

### 8.6 Restore, and a second device

A restored wallet reads `payout_hold` back (journal 9.1): Z, H and any confirmed choice. The hold alert reappears with "Gazpacho was restored; this hold was already known". A recorded choice is neither asked again nor spent twice (16.3a).

---

## 9. The same pattern for the other known attacks

The four lines of 3.1 applied to each known attack. Wording for an out-of-date close is SC-17's, recast into the pattern and into plain words ("old state" stays in spec-facing text only).

| Attack | What happened | Your money | What Gazpacho is doing | What you can do | Tier · colour | Log (Security) |
|---|---|---|---|---|---|---|
| **Payout held** (6.4a) | "Someone is holding up your payout" | "Your payout is safe" | "Not paying the holder; watching every block" | Wait: free / Pay Y now | at_risk · gold shield · "Safe:" | `payout_held` … `payout_hold_ended` |
| **Out-of-date close, being answered** (`old_state_answered`, SC-17) | "Your host tried to close your channel with an out-of-date balance" | "**At risk until the answer goes through**: 99,050 sats, before about 20:00 today (about 6 hours)" | "Answering it: sent, waiting for it to go through" | "Keep Gazpacho running" | at_risk · **tomato** warning · "At risk:" | `old_state_answered` |
| **Out-of-date close, answered and confirmed** | same | "Safe: you received 99,050 sats" | "Done. Gazpacho will not join this host again" | nothing | at_risk until seen · gold shield · "Safe:"; in Activity the green tick | same entry, outcome added; `host_caught_cheating` |
| **Pushed out again and again** (replacement cycling, `exit.md` CYC; 5.4 rule 3) | "Someone keeps pushing your [payout / payment claim] out of the queue" | "Your payout is safe" (payout) or "**At risk**: N sats, before about HH:MM" (a claim with a deadline) | "Sending it again each time, at no extra cost" | nothing, or "Keep Gazpacho running" before a deadline | gold shield, or tomato warning with a deadline | `pushed_out` (proposed) |
| **Servers disagree** (`chain_disagree`, exists) | "Your servers disagree about recent blocks" | "Nothing moves while they disagree" | "Waiting until two operators agree" | Check Connections | at_risk · gold shield · "Safe:" | `servers_disagree` (proposed) |
| **A payment the host does not settle** (`payment_unsettled`, `payment_at_risk`, NR 2.8) | "Your host has not settled a payment of n sats" | "Pending: protected by its own value" (or "rests on this phone", 10.5); "At risk: if your host closes now, this payment may be lost (n sats)" when `payment_at_risk` | "Waiting for your host; ready to claim it if your host closes" | nothing; the host goes first (no close button) | blue clock · "Pending:"; red warning · "At risk:" | `payment_unsettled`, `payment_at_risk` (10.10) |

**Pushed out: when it counts as an attack** (D-uxfee-16). One eviction can be ordinary mempool churn, and 5.4 rule 3 says a false eviction report costs nothing. Every seen eviction is therefore logged (`record`, Security filter). The alert is raised when the same transaction is evicted **twice**, with two servers reporting each eviction. The same two-server rule as holds is used, so that one server cannot raise it.

A design-2 payout's cycling and its hold are distinct: cycling pushes the payout out, while a hold sits in its way. When both happen, one strip line ("Someone is holding up your payout") covers them, and the Details list both.

---

## 10. Payment protection

Source: the owner's package (D-norefuse-pkg) and NO-REFUSALS (NR). This section designs only what the person sees; every rule is NR's. Strings that wait on an owner answer carry **[waits: …]** and are listed with their alternatives in 10.12.

### 10.1 In plain words

Gazpacho accepts every payment sent to you **[waits: A9]** (under (b): except a payment from 50,000 sats up to that day's protection level that your balance cannot back and no coin reserve covers; OA-1). A payment you have received is settled by your host in about a second. Until then it is **pending**, and Gazpacho lets only **one** payment per channel be pending at a time: the next one waits its turn. If your host stops settling a pending payment and closes the channel, Gazpacho claims the payment on chain. Payments of 50,000 sats or more are protected **[waits: A1b]**; a smaller one is protected by its own value, and your balance can help pay the claim fee (backing). Two towers keep the copies needed to claim, and one of the two is enough.

The screens say exactly this, in these words, with each waiting part switched by the owner's answer (10.12). They never say "safe" about a payment that is protected only by its own value or that rests on the phone, and they never ask the person to rely on the host or anyone else: they say what the wallet enforces and where its limit is.

### 10.2 The one status line

One line on Home, under the balance, always present, in three states (the owner's UX rule). Tapping it opens **Protection** (P2), which explains the state in full.

| State | When (tentative, D-uxfee-22) | Look | Line |
|---|---|---|---|
| **Protected** | No payment pending; at least one counting copy (a tower, your own tower or a backup folder) holds the current state; and backing has a balance to back with, or the coin reserve is set, or the person turned backing off | green, tick | "**Protected**" |
| **Building protection** | No payment pending, and one of: no counting copy has answered yet since joining; no balance yet, so backing has nothing to back with (a newcomer, until the first payment clears); no tower or backup configured (NR 2.6); both towers not answering (10.5) | grey, clock-in-circle | "**Building protection**" with a short reason after it: "· backing starts with your first payment", "· waiting for your towers", "· no tower or backup set" |
| **1 payment pending** | A payment released to the host and not settled for more than 10 seconds (D-norefuse-12's bound for a burst; with an honest host this hardly ever shows) | blue, clock, the word "Pending:" | "**1 payment pending**" (one per channel: "2 payments pending" with two channels) · "· rests on this phone" when 10.5's flag applies **[waits: A10]** |

`payment_at_risk` (10.6) does not change the line's words; it adds the red strip (warning icon, "At risk:") on every screen.

**Protection (P2)**, the detail behind the line, reads (recommended figures; 10.12):
> **Payments of 50,000 sats or more are protected.** Your host cannot keep one by waiting for high fees. **[waits: A1b, A9]**
> **Smaller payments are protected by their own value**, and your balance can pay up to half of itself, at most 50,000 sats and at most the payment, to help claim one. **[waits: the backing share]**
> **Protected only by its own value right now: 0 sats.** (NR's "unprotected right now", E_ch; while a small payment is pending: "20,000 sats".)
> **Towers:** 2 of 2 answering. One is enough.
> **Backing:** on. **Coin reserve:** off. **Strict mode:** off. Change in Settings.

The 50,000 rises when fees are high under A9 (a), and P2 then says "**Today, because fees are high: 73,000 sats or more.**" **[waits: A9]**.

### 10.3 What the person is told at join (the disclosure)

One block on the join screen (SC-13), **one disclosure, not several** (the free-hold line of 8.2 and the host's terms sit inside it). Recommended text (A9 (a), A1b's 33-day row at 50,000, A10 (c)):

> **What protects your payments**
> 1. **Every payment sent to you is accepted.** **[waits: A9]**
> 2. **Payments of 50,000 sats or more are protected:** your host cannot keep one by waiting for high fees. The exception is a rare fee spike beyond what the wallet plans for (about 2 in 100 months): then one larger payment can be lost, if the spike is high enough for its size (the largest any spike since 2017 could have taken: 141,993 sats). **[waits: A1b]**
> 3. **A smaller payment is protected by its own value only.** If your host stops settling it and then closes while fees stay very high for about half a day, that one payment can be lost: at most one payment per channel at a time, below 50,000 sats. When fees are high this line rises, and Gazpacho shows the figure. **[waits: A9]**
> 4. **Your own small payments still being sent** add at most 10,000 sats.
> 5. **If both your towers stop answering**, payments under 50,000 sats are still accepted, one at a time, and each then rests on this phone: open Gazpacho at least once a day until it settles. Larger payments are returned to the payer within minutes. **[waits: A10]**
> 6. **If someone holds up your payout** while you're away, it can wait until fees fall. It is not lost.
> 7. **This host passes on payments from 2,220 to 200,000 sats.** A payment outside that range is returned to the payer by the host, under its own terms (10.9).
> Details: how these figures are worked out

Line 7 appears only when the host's terms differ from the protocol's own limits, or always while production builds fix the largest payment at 200,000 (D-norefuse-11). Without a tower or a backup folder configured, a line 8 is added: "Without a tower or a backup folder, this wallet can hold at most 10,000 sats in this channel." (NR 2.6).

### 10.4 Backing: the consent at join, and its setting

Shown **once, at join**, directly after the disclosure, as its own card with two buttons; the default is on (the package):

> **Your balance protects your small payments.**
> Once you have a balance, part of it may pay the fee to claim a payment: **at most that payment's own amount, at most half your balance, and at most 50,000 sats**, and only if your host closes while fees are high. In that case it can cost you as much as the payment itself.
> You can change this or turn it off at any time in **Settings, Wallet, Spending by the app, Balance backing**.
> [ **Keep backing on** ]  [ Turn backing off ]

The cap is **min(payment, 50,000, half the balance)** (NR 3.1). "Half" is the recommended share **[waits: the backing share, D-norefuse-5]**; the alternatives read "a quarter of your balance" or "your whole balance". The text does not wait on A9 or A10. The choice is recorded as the standing consent (Q10: an earlier consent, the amounts echoed) with `who_decided` = you.

**The setting** (S1's "Balance backing" row, P12): On/Off; "Most from your balance for one payment": the payment's own amount, and never more than **50,000** sats (can be lowered) and never more than **half** of the balance (¼, ½ or all); and the opt-in **"Back up to 4 times the payment"** ("to the floor", NR 6.5), whose consent says: "**Up to 4 times the payment** (at most half your balance, and at most 50,000 sats). That is **more than the payment is worth**." Each change shows the new limit on an example payment ("For a 20,000-sat payment with your 120,000-sat balance: at most 20,000 sats") and asks once.

### 10.5 Towers: two, and one is enough

Settings, Protection, **Towers** (P9):
> **Towers: 2 of 2 answering.** Each keeps the copies needed to claim your payments and your payout. One is enough.

With one not answering: "**1 of 2 answering. One is enough:** payments go on as usual. Gazpacho keeps trying the other." No alert (NR 2.8). A pending payment's detail then shows "**Held by one of your two towers.**" (NR 4.3a).

With none answering for 10 minutes, the `towers_down` item (blue clock, "Waiting:", tier `important`; D-uxfee-24), the status line reads "Building protection · waiting for your towers", and its text depends on A10 **[waits: A10]**:
- **(c), recommended:** "**Your towers are not answering.** Payments under 50,000 sats are still accepted, one at a time; until a tower answers, each rests on this phone: open Gazpacho at least once a day until it settles. Larger payments are returned to the payer within minutes." A payment released this way carries the flag "**rests on this phone**" on the status line ("1 payment pending · rests on this phone"), in its detail and in Activity ("depended on this phone").
- **(b):** "**Your towers are not answering.** Until one answers, payments sent to you are returned to the payer within minutes." No flag.
- **(a):** "**Your towers are not answering.** Payments sent to you wait for a tower; if none answers within about 8 hours, they are returned to the payer." No flag.

No tower or backup configured: "**Without a tower or a backup folder, this wallet can hold at most 10,000 sats in this channel.**" (NR 2.6) on the Towers screen and the join screen.

### 10.6 A pending payment

The payment's own screen (P4), from the status line or Activity:
> **Pending: 20,000 sats from Corner Bakery**
> Received. Your host has not settled it yet. Payments usually settle in about a second.

After the grace, `payment_unsettled` (blue, "Pending:"), in the four lines:
1. "**Your host has not settled a payment of 20,000 sats** for 30 minutes."
2. "**This payment is protected by its own value only (20,000 sats).** It stays claimable unless fees stay very high for about half a day when your host closes." (Details: "very high" is above 129 sat/vB, the claim's highest rate.) Or, for a payment released while both towers were down **[waits: A10 (c)]**: "**This payment rests on this phone:** open Gazpacho at least once a day until your host settles it." Or, at or above the protection level: "**This payment is protected.**"
3. "**Gazpacho is waiting for your host**, and is ready to claim the payment if your host closes. Your balance can help pay the claim fee: at most 20,000 sats (your backing limit)."
4. "**Nothing to do now.** Keeping Gazpacho running helps." There is no "close the channel" button: the host goes first (the package).

Under it, when they apply:
- "**Held by one of your two towers.**" (NR 4.3a; no alert).
- "**Another payment of 5,000 sats is waiting its turn.** Gazpacho takes one payment at a time on this channel; it goes through when this one settles." (NR-2.)
- "**This channel cannot receive until your host settles or until Sat 9 Jan.** Payments waiting for it were returned to the payer; new invoices use your other channels." (The stalled channel, NR 4.2.)

`payment_at_risk` (NR 2.8, D-norefuse-13): the red strip on every screen, warning icon, "**At risk:** If your host closes now, this payment may be lost (20,000 sats)." It clears when the payment settles or the condition ends. Its four lines keep 3 and 4 above; line 2 adds "Fees are now above what this payment can pay to be claimed." and "**Beyond your backing limit (at most 20,000 sats), your balance and your payout are not at risk from this.**" (never "the rest of your balance", which a reader takes as a blanket "safe") One alert per condition, never one per small payment that settles normally.

### 10.7 The opt-ins

Settings, **Protection**, "Advanced (optional)" (P11). All off or at their defaults; each opens one consent screen that **echoes the amounts** and is saved with `who_decided` = you (NR 6):

| Opt-in | Row | Consent screen, main text |
|---|---|---|
| **Own tower** | "Own tower: none. Add" | "**Add a tower you run.** Its answer alone lets a payment go through (one tower is enough), and it may also hold your backing's claims. Gazpacho checks that it answers before saving." |
| **Own servers** | "Block and fee servers: 3 public. Use your own" | "**Use your own servers for blocks and fees.** Gazpacho then reads fees from sources your host cannot touch. Keep at least two, or a node of your own: with fewer answering, Gazpacho assumes fees are high and the protection line shown at join rises to at least 150,000 sats until they answer." **[waits: A9]** (under (b), "…payments from 50,000 to 149,999 sats are returned to the payer until they answer") |
| **Strict mode** | "Strict mode: off" | "**Return payments that cannot be protected now.** With strict mode on, a payment that would be protected only by its own value, and every payment while both towers are down, is **returned to the payer**; and a payment goes through only when both towers have answered. At today's fees that means payments **below 50,000 sats** are returned unless your balance or coin reserve lifts them. The payer sees the payment fail and can try again or pay another way." **[waits: A1b, A9]** for the figure |
| **Coin reserve** | "Coin reserve: off. Set up" | "**Set aside one coin of your own** to help claim a payment. Suggested size: **66,734 sats**; with it, any payment is as protected as a 50,000-sat one. It is spent only if your host closes while a payment is pending and fees are high, and then only what the claim needs. One coin serves one channel at a time. Your towers will know which coin is your reserve." **[waits: A1b]** (105,418 at 78,000; under A9 (b) also "57,638 covers just payments from 50,000 to 77,999") |
| **Backing cap** | "Balance backing: on · at most the payment, 50,000 sats, half your balance" | 10.4 |

The coin reserve is called a **coin reserve**, never "insurance": nobody else covers the money; it is the person's own coin, used by rules the wallet enforces.

### 10.8 Spending by the app

The settings group of 2.1 lists backing and the coin reserve beside fee help, because both can spend by themselves (M5 of the review). The "On-chain coins" card reads "**None needed for payouts.** Optional: a coin reserve protects payments sooner."

### 10.9 The host picker's terms

Each host card in the picker (P16) shows, in plain words, beside its fees and factory length:
> **Passes on payments from 2,220 to 200,000 sats.** (the host's `payment_min_sat` and `payment_max_sat`; 200,000 is fixed in production builds, NR 8.7, D-norefuse-11)
> **Payments of 50,000 sats or more are protected in this host's factories.** **[waits: A1b]** (for 31–90-day factories the figure is the row's: 78,000 at the owner's tentative A1b)

and, in its detail, "A payment outside this range is returned to the payer by the host, under its own terms." No host badge is shown for a host-funded allowance: it is later, not built (NR 9).

### 10.10 The log

Activity entries, under **Payments** (and **Security** where marked), names proposed, no record number taken (12, S9):

| Entry | When | Shows |
|---|---|---|
| Mark on a payment entry | a payment released below its protection level, or without towers | "protected by its own value" or "depended on this phone" **[waits: A10]** for the second |
| `payment_unsettled` (Security) | NR 2.8 | the four lines of 10.6, frozen |
| `payment_at_risk` (Security) | NR 2.8 | as above, with the fee level from two servers |
| `claim_broadcast` (Security) | each claim broadcast after a host's close | the rate it cleared, and the sats the balance or reserve paid (0 when a claim from the payment alone cleared) |
| `towers_down` | NR 2.8 | what the wallet did with payments meanwhile |
| `payment_returned` (shows the "Returned to payer" chip) | strict mode, capacity, a stalled channel, towers down, the host's terms, no copy configured, or under A9 (b) above what can be protected | the reason in words, e.g. "Returned to the payer: strict mode is on, and this payment could not be protected now." |
| `settings_changed` | backing, the reserve, strict mode, own tower, own servers | old and new values, the consent text shown |

### 10.11 What these screens never do

- No "close the channel" button or nudge for a pending payment: the host goes first.
- No "stuck", "may need chain" or "refused" wording, and no permanent "Refusals" filter.
- No blanket "your balance is safe" while a payment is pending.
- No call to rely on a party; no "insurance".
- No event names on a locked screen by default (3.3).

### 10.12 Strings waiting on the owner's answers

Each is shown in the doc and the mockup with its recommended text; the mockup's "Owner answers" controls switch to the alternatives.

| # | Where | Waits on | Recommended text | Alternative(s) |
|---|---|---|---|---|
| OA-1 | Join line 1 (10.3); P3's first line (a newcomer's Home) | **A9** (D-norefuse-14) | (a), no cap: "Every payment sent to you is accepted." | (b), cap 49,999: "Every payment sent to you is accepted, except a single payment from 50,000 up to 73,000 sats that your balance or your coin reserve cannot protect: it is returned to the payer within minutes." (shown only while that upper figure is above 50,000). P3: "Payments sent to you are accepted, except that on high-fee days a payment from 50,000 sats up to that day's protection level is returned to the payer, unless your balance can back it or a coin reserve covers it." (at A1b 67,000 or 78,000: every day, "up to that day's protection level (67,000 sats, more on high-fee days)") |
| OA-2 | Join line 3, the bound "below B" | **A9** | (a): "below 50,000 sats. When fees are high this line rises, and Gazpacho shows the figure." | (b): "below 50,000 sats." (fixed; no "rises") |
| OA-3 | Join line 2, P2, host card, strict mode: the protection level X and "about 2 in 100 months" | **A1b** (D-norefuse-22), and A9 | 33-day row: "50,000 sats", "about 2 in 100 months" | 67,000: "67,000 sats", "about 1 in 100 months"; 78,000 (the owner's tentative): "78,000 sats", "about 1 in 100 months" |
| OA-4 | P2: "Today, because fees are high: 73,000 sats or more" | **A9** | (a): shown on high-fee days | (b): not shown; instead "Today, payments from 50,000 to 72,999 sats that backing cannot lift are returned to the payer." |
| OA-5 | Activity reason for a band payment returned | **A9** | (a): none (no such return) | (b): "Returned to the payer: above 49,999 sats and not yet protectable (fees are high). Your balance or a coin reserve can lift this." |
| OA-6 | Invoice note | **A9** | (a): none | (b): "Invoices are capped at 49,999 sats while fees are high." |
| OA-7 | Coin reserve offered at join for 31–90-day factories, and its size | **A9** (d2), **A1b** | offered, "Suggested size: 66,734 sats" | not offered at join; 105,418 at 78,000; 57,638 for just the band under (b) |
| OA-8 | `towers_down` text, the "rests on this phone" flag and its `payment_unsettled` / `payment_at_risk` texts, the status line while towers are down, join line 5 | **A10** (D-norefuse-4) | (c): as 10.5 (c), with the flag | (b): "returned to the payer within minutes", no flag; (a): "returned to the payer after about 8 hours", no flag |
| OA-9 | Returned-payment reason, payer timing | **A10** | (c)/(b): "within minutes" | (a): "after several hours" |
| OA-10 | Backing's "half your balance" (10.4, S1, P2, P12) | **the backing share** (D-norefuse-5) | "half your balance" | "a quarter of your balance"; "your whole balance" |
| OA-11 | Own servers' fallback (10.7) | **A9** | (a): "the protection line … rises to at least 150,000 sats" | (b): "payments from 50,000 to 149,999 sats are returned to the payer until they answer" |

The backing consent's other figures (the payment's own amount, 50,000) follow the package as decided and do not wait.

---

## 11. The screen list (the mockup)

`docs/ux/mockups/payout-fee-help.html`: one self-contained page with phone-sized frames side by side, and a switcher that shows all frames, one flow, or one screen. Its scenario controls (the payout size: 20,000, 100,000 or 1,000,000 sats; the selected preset) change the numbers on the setting screens. Its **"Owner answers"** controls (A9 (a)/(b); A10 (c)/(b)/(a); A1b 50,000/67,000/78,000; the backing share ½/¼/all) switch every string of 10.12 between its recommended text and its alternatives; each such string is drawn with a dotted underline and a tag naming the answer it waits on. It uses no external file, font or script.

| Id | Screen | Section |
|---|---|---|
| S1 | Settings, Wallet: the "Spending by the app" group: fee help, **balance backing, coin reserve**; the coin card reworded | 2.1, 10.8 |
| S2 | The fee help sheet: four presets, promises in sats on this payout | 2.2 |
| S3 | "Set my own limits" (Custom) | 2.3 |
| S4 | Factory card: "What the app will do by itself" with the payout line | 2.1 |
| F1 | Fee wait W1: fee help working | 4.1 |
| F2 | Fee wait W2: waiting at the limit | 4.2 |
| F3 | Fee wait W3: Off, asking | 4.3 |
| F4 | Payout came through (no hold) | 4.5 |
| N1 | Notifications on a locked screen: **neutral by default** | 3.3 |
| N2 | Settings, Notifications: "Show details in notifications" (opt-in, off), with the descriptive texts | 3.3 |
| H1 | Home with the hold in the strip (gold shield, "Safe:"), the status line beside it | 5.2, 10.2 |
| H2 | Hold detail: occupant, Y possible | 5.3 |
| H3 | Hold detail: the host's commitment (competitor), with the folds open, no payment pending | 5.3 |
| H3b | Hold detail: the host's commitment, a payment pending; "Pay now" not offered (D-uxfee-29) | 8.5 |
| H4 | Hold detail: Y above a quarter (cannot be ended now) | 5.3, 8.3 |
| H5 | Hold detail: no fee estimate (choose an amount) | 5.3 |
| H6 | Pay now: the confirm | 5.5 |
| H7 | Paid, waiting for a block | 5.6 |
| H8 | The holder raised its fee: asked again | 5.3 |
| H9 | Resolved: came through after waiting | 5.7 |
| H10 | Resolved: the host's transaction mined instead | 5.7 |
| E1 | One server alone reports a hold | 6 |
| E2 | Several payouts held: the list | 8.4 |
| E3 | The host closes your channel instead (pays b), **no payment pending** | 8.5 |
| E3b | The host closes your channel instead, **a payment pending**: Gazpacho claims it; the backing limit | 8.5 |
| E4 | Opened after being closed at the end date | 8.1 |
| L1 | Activity, Security filter (no "Refusals" chip; resolved entries green) | 7 |
| L2 | A hold's log entry | 7.2 |
| L3 | The shared pattern applied to an out-of-date close (red warning, "At risk:"); was P1 | 9 |
| L4 | Activity, Payments: the marks "protected by its own value" / "depended on this phone", and the "Returned to payer" chip shown because such an entry exists | 10.10 |
| P1 | Home: the status line, **Protected** | 10.2 |
| P2 | Protection: the detail behind the status line | 10.2 |
| P3 | Home: **Building protection** (a newcomer) | 10.2 |
| P4 | Home: **1 payment pending** | 10.2, 10.6 |
| P5 | A pending payment: `payment_unsettled`, protected by its own value, held by one of two towers, a second payment waiting, the stalled channel | 10.6 |
| P6 | `payment_at_risk`: the red strip | 10.6 |
| P7 | Join: the disclosure, in plain words | 10.3 |
| P8 | Join: the backing consent, once | 10.4 |
| P9 | Towers: 1 of 2 answering (one is enough); the no-copy limit line | 10.5 |
| P10 | Towers down: `towers_down`, the "rests on this phone" flag | 10.5 |
| P11 | Settings, Protection: the opt-ins | 10.7 |
| P12 | Balance backing: the setting and the "4 times" opt-in | 10.4 |
| P13 | Strict mode: the consent | 10.7 |
| P14 | Coin reserve: the consent | 10.7 |
| P15 | Own tower and own servers | 10.7 |
| P16 | The host picker, with the host's terms | 10.9 |

---

## 12. What building it needs (proposed spec edits, not made here)

Each item is a SAFE-lane change of its own, for the owner and the spec's owners. This PR makes none of them.

- **S1. Stop automatic raises during a live hold** (owner decision 2; fee study D-feestudy-6). `exit.md` 6.4a step 3 today lets the automatic child bid up to L against any contest. It should read: while a hold is live (`exit_payout_held` raised), the wallet signs no new automatic child on that payout, keeps pushing the highest it already holds (H), and spends more only by 16.3a.
- **S2. The fee help setting** in `local-api.md` (Settings, Wallet): `payout_fee_help: { "preset": "off"|"low"|"normal"|"high"|"custom", "share_pct", "limit_sat", "ceiling_sat_vb", "wait_blocks" }`, kind B, a `settings_changed` entry. The exit engine's L becomes min(L, the preset's limit), as the fee study's L_preset says. Off makes no automatic child; after 3 blocks it raises the ask.
- **S3. "Pay now" without a hold** (W2, W3). 16.3a refuses `not_held`. A sibling pair `POST …/exit/raise/preview` and `POST …/exit/raise` is needed: the same confirm, Y = o(r) at the moment, at most 25%, recorded as `exit_spend` with a new `what` value. Without it, W2 and W3 can only offer "wait" and "change fee help".
- **S4. Attention code `payout_waiting_for_fees`** (`important`; params `factory_id`, `payout_txid`, `reason`: `off_asking`, `at_limit` or `above_quarter`, `estimate_sat_vb`, `pay_now_sat`).
- **S5. Activity kinds** of 7.2 (`payout_held`, `payout_hold_changed`, `hold_paid`, `payout_hold_ended`, `payout_hold_unconfirmed`, `payout_waiting`, `host_close_instead`, `pushed_out`, `servers_disagree`) and the `show=security` filter. No journal record number is taken here: the entries ride in the batches of `payout_hold` and `exit_spend`, as 19.2's entries do. Whoever specifies them takes the numbers then, after the usual `git grep` across branches.
- **S6. `exit_payout_held` params**: add `servers_agreed` and `servers_asked` (counts and names) for the Details. Also add a `stuck` contest value, or the screen cannot word the stuck case.
- **S7. The notification texts of 3.3** as the program's own (UX-S7 is still a proposal): one neutral text by default; the descriptive texts only with the opt-in (S11).
- **S8. The pushed-out threshold** of section 9 (D-uxfee-16), in `exit.md` 5.4.
- **S9. Payment-protection activity kinds** of 10.10 (`payment_returned` with its reasons, `claim_broadcast`, the two marks) and the status line's three states as an API field (for example `protection_status`: `protected`, `building`, `pending`, with `pending_count`, `reason` and `rests_on_phone`). Names only; no journal record number, field number or rule id is taken here.
- **S10. The backing consent** recorded at join with the amounts shown (NR 3.1, Q10), and the backing setting's API (on/off, share, most per payment, the "4 times" opt-in), with the signer's check (NR 3.2 G-3).
- **S11. The notification-details opt-in** (`notifications.details`, off by default) and the neutral default text (3.3).
- **S12. The host's terms** (`payment_min_sat`, `payment_max_sat`) in the host list the picker reads (NR 8.7).
- **S13. A payout confirmed in place of the host's commitment while a payment is pending**: `exit.md` should state what happens to the pending payment's claim, so H3b can offer "Pay now" with its effect stated (D-uxfee-29).

---

## 13. Decisions

Each is tentative, for the owner. The coordinator adds register rows.

- `D-uxfee-1 [OPTIONS] Where the fee help lives — owner: a wallet setting — options: (a) Settings, Wallet only; (b) per factory; (c) Settings, Wallet, repeated read-only on each factory's "What the app will do by itself" and on the join screen — choice: (c); one setting as the owner asked, seen where the payout is — revisit if people ask for per-factory settings.`
- `D-uxfee-2 [OPTIONS] Which payout the promises describe — options: a percentage only; an example payout; the person's own payouts — choice: the person's largest payout, with each payout listed under the cards; an example of 100,000 sats only when there is no factory — revisit with screen tests.`
- `D-uxfee-3 [OPTIONS] How time is promised — options: no odds ("usually"); odds from 2024–2026; both periods side by side — choice: "N in 10 payouts like yours" from 2024–2026 on the card, the harder years since 2017 behind "More about these numbers"; a hold never gets a time (16.3a) — revisit when block-by-block data replaces the coarse series.`
- `D-uxfee-4 [OPTIONS] A preset above the automatic-spend cap (19.2, default 10,000) — options: (a) show both, effective worst = the lower, asks above the cap; (b) choosing the preset raises the cap; (c) payouts exempt from the cap — choice: (a); (b) loosens a ceiling automatically (automation policy 1.6) and (c) loosens a check — revisit with the owner's figure for the cap (D-feecap-1). Since 2026-12-21 (owner) Normal's sat limit is 10,000, the cap's default, so only High and Custom limits can reach above it.`
- `D-uxfee-5 [OPTIONS] Advanced limits — options: hidden behind a link; on the main sheet; none — choice: a link at the bottom of the sheet, four fields with fixed bounds (share ≤ 25%), and a live line naming which number binds; concept H's preset-becomes-Custom pattern — revisit if nobody uses them (then remove).`
- `D-uxfee-6 Colour of an attack that cannot take money — owner, 2026-12-21 (the package's red/gold rule): gold for an attack that cannot take money, red only for money at risk; was [DEVIATION] from concept H's tomato for every at_risk item — changed in round 1: never by colour alone; gold carries the shield and the word "Safe:", red the warning triangle and "At risk:"; a resolved item turns gold or green — revisit only with concept H's owner, for concept H's own screens.`
- `D-uxfee-7 [OPTIONS] Notification repeats during a hold — options: none after the first; daily; at each change that needs a new answer — choice: at the start, at a change that needs a new answer (the holder above the confirmed amount; Y now possible), and at the end; waiting costs nothing, so nagging only teaches people to ignore alerts; the text itself is neutral by default (D-uxfee-21) — revisit after signet users.`
- `D-uxfee-8 [OPTIONS] The word "attack" — options: "attack" in alerts; "holding up" in alerts and "Security" as the filter — choice: the latter; it says what happened without alarm, and the filter groups it with the other attacks — revisit with screen tests.`
- `D-uxfee-9 [OPTIONS] Naming the holder — options: never name; always "your host"; by evidence — choice: by evidence: "your host" for its commitment (only it can send it), "most likely your host" for a tree transaction, "we can't tell" for an occupant or a conflict that does not go through — revisit if the host's tree transactions become distinguishable.`
- `D-uxfee-10 [OPTIONS] A lone server's report — spec: no hold (6.4a N-M1); owner: always detected — options: silent; log only; log + quiet heads_up; full alert — choice: log + a grey heads_up line once, no notification, no pay button; after the same server is alone 3 times, a recommended item to replace it — revisit the "3".`
- `D-uxfee-11 [OPTIONS] Where the security log lives — options: a separate security screen; a Security filter in Activity — choice: the filter; one history, as concept H has; linked from the Home card — revisit if it grows.`
- `D-uxfee-12 [OPTIONS] What a hold entry records — choice: time, height, factory, payout txid and kind, contest, conflicting txids, Z, Y, the 25% limit, servers asked and agreed, H, the person's choice and the outcome; never keys, words, passphrase, signatures, preimages or credentials — revisit when S5 is specified.`
- `D-uxfee-13 [OPTIONS] Paying a hold from outside the payout (a coin of one's own, the reserve, #295 4.3d) — options: payout only (16.3a today); also an outside coin — choice: payout only now; an outside coin later, as an option on the same confirm — revisit with the reserve's design.`
- `D-uxfee-14 [OPTIONS] Several held payouts — options: pay all at once; one confirm each — choice: one confirm each, one strip line with a count, one list; 16.3a takes one payout per call and a sum hides what each payment buys — revisit if people hold many factories.`
- `D-uxfee-15 [OPTIONS] The host's commitment that pays b ≥ the payout less o(r), no payment pending — options: full hold alert; nothing; log + quiet heads_up, escalating to a hold if it does not go through for 2 blocks — choice: the last; with nothing pending the person loses nothing and it is how channels normally close, but one that waits is a hold in effect; until b is known it is shown as a hold. With a payment pending, D-uxfee-23 applies — revisit with the owner's reading of decision 1 ("every known attack").`
- `D-uxfee-16 [OPTIONS] When repeated push-outs count as an attack — options: every eviction; two evictions of the same transaction reported by two servers; never — choice: every eviction logged, the alert at the second eviction with two servers each time — revisit with the cycling tests (exit.md CYC).`
- `D-uxfee-17 [UNCLEAR] "Pay now" while only waiting for fees — 16.3a refuses without a live hold — options: offer it (needs S3); offer only "wait" and "change fee help" — choice: designed with S3, flagged; the mockup shows it — revisit when S3 is decided.`
- `D-uxfee-18 [UNCLEAR] Off's "then ask" timing — options: ask at once when the first try is not mined in the next block; after 3 blocks; after 6 — choice: after 3 blocks (Normal's wait), so a brief rise does not ask — revisit with block-by-block data (D-feestudy-4).`
- `D-uxfee-19 [UNCLEAR] Normal's odds on a 1,000,000-sat payout after the sat limit fell to 10,000 (owner, 2026-12-21) — the fee study's figures for that payout were replayed with 12,000, where Normal's worst was 11,502 (its 50 sat/vB ceiling) — options: (a) keep the 12,000 replay's odds with the worst shown as 10,000; (b) re-run the replay at 10,000 before showing odds for payouts above 100,000 — choice: (a) in the mockup, labelled; the limit binds only on payouts above 100,000 sats and only in the few blocks above about 43 sat/vB, so the odds can only fall slightly — revisit when the fee study is re-run (D-feestudy-1).`
- `D-uxfee-20 [UNCLEAR] Normal at its full 10,000 against the 10,000 cap — the cap judges the package (the payout's pre-paid fee plus the child, feecap.h FC-1), so a full Normal bid is a few hundred sats over and is asked — options: (a) keep, and word the card without a cap note (the ask comes as its own question); (b) word Normal's card "asks first at its limit"; (c) Normal's sats = the cap less the payout's fee (a spec change) — choice: (a), the owner asked that the default's card lose the asks-first explanation; (c) is for the owner — revisit with D-feecap-1.`
- `D-uxfee-21 [OPTIONS] Lock-screen text — owner 2026-12-08: minimal by default; the package: neutral — options: (a) one neutral text for every event; (b) two neutral texts ("there is an update" and "Gazpacho needs you", the second for red items); (c) the event named (round 0) — choice: (a), with the descriptive texts as an opt-in in Settings, Notifications, off by default; (b) still tells a reader of the locked phone that something is wrong, and (c) names a wallet in a dispute and gives phishing a template — revisit if signet users miss an out-of-date close (the one case where keeping the app running matters within hours).`
- `D-uxfee-22 [UNCLEAR] When the status line shows each state — the package names the three states, not their conditions — options for "1 payment pending": any released unsettled payment (flickers on every payment); unsettled for more than 10 seconds (NR's bound for a burst, D-norefuse-12); only after payment_unsettled's grace — choice: more than 10 seconds; for "Building protection": no counting copy yet, no balance for backing yet, no copy configured, or towers down; "Protected" otherwise, including when the person turned backing off (their choice, disclosed in P2) — revisit with the owner and with signet settle times.`
- `D-uxfee-23 [OPTIONS] The host's close while a payment is pending (review H2) — round 0: "Nothing to do … spends nothing" — options: one message for every close; split on a payment pending — choice: split: with one pending, "1 payment pending", "Gazpacho is claiming it", the backing limit in sats, and the link to payment_at_risk; never "spends nothing"; no close button or nudge (the host goes first) — revisit when the claim ladder's regtests (NR HH-17) show what a person sees in time.`
- `D-uxfee-24 [UNCLEAR] Tier of towers_down (NR 2.8 names the alert, not its tier) — options: at_risk (strip on every screen); important (blue, Home and Protection); heads_up — choice: important, blue clock, "Waiting:", with the status line "Building protection · waiting for your towers"; it is not an attack and no money is at risk until a payment is released on the phone alone, which raises payment_at_risk if unsettled — revisit with A10.`
- `D-uxfee-25 [OPTIONS] Where the opt-ins live — options: all under Spending by the app; a new Settings, Protection page; both — choice: a Protection page for towers, servers, strict mode and the reserve; balance backing and the reserve also listed under Spending by the app because they spend by themselves (review M5), opening the same setting — revisit with concept H's settings map.`
- `D-uxfee-26 [OPTIONS] Returned payments in Activity (review M2) — options: a permanent "Refusals" chip (round 0); a "Returned to payer" chip only while such an entry exists; no chip, the reason inside Payments only — choice: the chip only while such an entry exists, each entry with its reason; a permanent chip says refusals are normal, which contradicts "accept every payment" — revisit if returns turn out frequent on signet.`
- `D-uxfee-27 [OPTIONS] Strings that wait on A9, A10, A1b and the backing share — options: leave them out until answered; write one; write the recommended text with the alternatives — choice: the recommended text (NR's recommendations: A9 (a), A10 (c), A1b's 33-day row at 50,000, share ½) with every alternative, listed in 10.12 and switchable in the mockup — revisit at each owner answer: delete the losing alternatives.`
- `D-uxfee-28 [UNCLEAR] The host's terms line at join (D-norefuse-11: "allow and disclose") — options: always; only when the host's terms are narrower than the protocol's — choice: always while production builds fix the largest payment at 200,000, then only when narrower — revisit when payment_max_sat becomes a free term.`

- `D-uxfee-29 [UNCLEAR] "Pay now" on a hold by the host's commitment while a payment is pending (rev353 re-check 1, R1-L2) — exit.md 6.4a and NR settle the claim after the host's close (E3b), not what paying to replace the host's commitment does to the pending payment's claim — options: (a) offer "Pay now" as in H3 and say what happens to the claim (needs the exit spec to state it); (b) hide "Pay now" while a payment is pending, offer "Wait: free" and say it returns when the payment settles; (c) offer it with a warning that the claim's outcome is unknown — choice: (b); waiting is free and the payout is not at risk, while a spend whose effect on the payment cannot be stated breaks 10.1's rule of saying what the wallet enforces — revisit when the exit spec says how a payout confirmed in place of the host's commitment treats a pending payment (a spec job, section 12).`

Nothing here is milestone-only.

---

## 14. Questions for the owner

Answered since round 0: gold for an attack that cannot take money, red for money at risk (owner, 2026-12-21; D-uxfee-6); neutral lock-screen text (owner, 2026-12-08, and the package; D-uxfee-21).

1. **The host's fair close** (D-uxfee-15): is a quiet message enough while it moves, with nothing pending, and the full alert only if it does not go through for 2 blocks?
2. **"Pay now" when only fees are high** (D-uxfee-17): do you want it? It needs one new API pair (S3).
3. **Stop automatic raises during a hold** (S1) changes `exit.md` 6.4a. Shall a spec job make that edit?
4. **The status line's conditions** (D-uxfee-22): is a newcomer with no balance "Building protection", and does a person who turned backing off still see "Protected"?
5. **A9, A10, A1b and the backing share** (10.12): every waiting string is written both ways; your answers pick one.

---

## 15. Changes, round 1

Answers review `rev353` (NACK at `44a9a99b`), measured against the owner's package (D-norefuse-pkg) and NO-REFUSALS at #359 `53a2114c`.

| Finding | Fix | Where |
|---|---|---|
| H1 payment protection absent | New section 10 and screens P1–P16: the status line (Protected / Building protection / 1 payment pending), the join disclosure, the backing consent with its cap and how to change it, towers (one of two enough; towers down; "rests on this phone"), a pending payment (own value, one tower, a payment waiting behind, the stalled channel), `payment_at_risk`, the opt-ins (own tower, own servers, strict mode, coin reserve, backing cap) with consent screens echoing amounts, the host picker's terms, the no-copy limit line, the log | 10, 11; mockup P1–P16, L4 |
| H2 "spends nothing" / "Nothing to do" / "what you are owed" | Split on a payment pending; with one pending: "Gazpacho is claiming it", the backing limit in sats, the link to `payment_at_risk`, claim broadcasts logged with what the balance paid; "what you are owed" removed; no close nudge (the host goes first) | 5.7, 8.5, 9; mockup E3, E3b, H3 |
| H3 named lock-screen events | One neutral text by default; descriptive texts an opt-in, off by default, in Settings, Notifications; no "now" | 3.3, S7, S11, D-uxfee-21; mockup N1, N2 |
| M1 lane | SAFE (design), at the top of the doc and the PR body | header |
| M2 "Refusals" filter | Removed; "Returned to payer" chip only while such an entry exists, each with its reason | 7.1, 10.10, D-uxfee-26; mockup L1, L4 |
| M3 unconditional "Your balance is safe" | "Your payout is safe" on hold screens and strips; the status line beside it when a payment is pending | 0, 3.1, 4, 5, 8, 9; mockup |
| M4 "stuck" | "waiting behind", "has not gone through for 2 blocks"; "stuck rule" kept in spec-facing text only | 5, 6, 8.5; mockup |
| M5 spending group without backing | Backing and coin-reserve rows; the coin card reworded | 2.1, 10.8; mockup S1 |
| M6 gold vs red by hue only | Icon and first word per tier: shield + "Safe:", warning + "At risk:", clock + "Pending:"/"Waiting:" | 3.2; mockup CSS and strips |
| M7 one tower | "one of your towers", "one is enough", both towers down said once | 2.2, 5.4, 8.1, 10.5; mockup S2, E4, P9, P10 |
| M8 jargon | Main lines in sats and time; rates and heights in Details; "out-of-date balance", "will not join this host again", "by another route", "recent blocks" | 4, 5, 9; mockup |
| L1 keyboard and screen reader | Every clickable element is a button or has `role="button"`, `tabindex="0"` and Enter/Space; icons `aria-hidden`; the gauge has a text alternative | mockup |
| L2 small type | 12 px at least; the lock-screen note at full opacity | mockup CSS |
| L3 red after the money is safe | Green tick once confirmed | 3.2; mockup L1 |
| L4 "payment" for the fee | "Fee sent", "your 13,778-sat fee" | 5.3, 5.5, 5.6; mockup H6–H8 |
| L5 answered decisions still open | D-uxfee-6 now the owner's; questions 1 and 4 answered; basis names the package and #359 | header, 13, 14 |
| L6 free-hold line separate | Inside the one join disclosure (line 6) | 8.2, 10.3; mockup P7 |
| Nits "refused" for payouts, "or lying" | "Gazpacho will not pay more than a quarter"; "It may be wrong" | 0, 2.4, 6; mockup E1 |

The old-state pattern screen P1 is renamed L3, so that P names the payment-protection flow. No journal record code, field number, signer rule id or rule-registry id is taken.

## 15b. Changes, round 2

Answers review `rev353`, re-check 1 (NACK at `649f0697`).

| Finding | Fix | Where |
|---|---|---|
| R1-M1 P3 "Every payment sent to you is accepted." without the A9 mark | P3's first line is drawn from its own A9 string and switches with the owner-answer control: (a) "Every payment sent to you is accepted."; (b) payments from 50,000 sats up to that day's protection level are returned unless the balance can back them or a coin reserve covers them. OA-1 lists P3; 10.1 marks its A9 and A1b parts | 10.1, 10.12; mockup P3 |
| R1-L1 P6 "the rest of your balance" | "Beyond your backing limit (at most 20,000 sats), your balance and your payout are not at risk from this." Added to 10.6 | 10.6; mockup P6 |
| R1-L2 H3 designed only with no payment pending | New H3b: status line "1 payment pending", line 2 names the claim and the backing limit, "Pay now" not offered while a payment is pending (D-uxfee-29 [UNCLEAR], S13) | 8.5, 11, 12, 13; mockup H3, H3b |
| Nit: "at no cost to your balance" | "at no cost to your payout" | 4.4 |
| Nit: stale PR body | Screen list and count refreshed; one gates statement | PR body |

Re-checked for other strings that assert what an open owner answer decides: 10.1's "accepts every payment" and "50,000 sats or more" now carry their marks, and 7.1's reason names A9 (b); every other such string in the mockup is already drawn from an owner-answer string.
