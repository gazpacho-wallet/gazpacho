# Payout fee help and hold alerts: the design

UX design, 2026-12-21, job `uxfee`. **FAST lane, documents only**: a design and a clickable mockup (`docs/ux/mockups/payout-fee-help.html`). No spec text, code or test changes here. Where the design needs a spec change, section 11 lists it as a proposal; each such change is SAFE-lane work of its own.

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**What it designs.** The owner wants to see two things before they are built:
- the wallet setting that decides how much Gazpacho may add in fees, by itself, to get a payout mined (the "fee help");
- what the person sees when a payout is slow: because fees are high (nobody's fault), or because someone is holding it up on purpose (an attack).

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
10. The screen list (the mockup)
11. What building it needs (proposed spec edits, not made here)
12. Decisions
13. Questions for the owner

---

## 0. The short answer

- **Where it lives:** Settings, Wallet, beside the routing limit and the automatic-spend cap. It reads in one line: **"Fee help for payouts: Normal · at most 10,000 sats on your 100,000-sat payout"**. Each factory's card repeats it under "What the app will do by itself".
- **Tapping it** opens a sheet with four choices: Off, Low, Normal and High. Each states two things about *your* largest payout: **how soon it usually goes through**, and **the most it can ever cost you in sats**. The typical cost is shown in small print. "Set my own limits" at the bottom opens the advanced limits, which the person never needs to see.
- **Two kinds of alert, which never look alike:**
  - **"Waiting for lower fees"** is calm. Nobody did anything wrong. It is shown on Home and the factory only, and a notification is sent only when the app is asking a question.
  - **"Someone is holding up your payout"** is a security alert. It is always detected, always logged and always notified. It stays in the strip on every screen until it ends, and its first line after the headline is always **"Your balance is safe."**
- **The hold screen** offers two choices, with the free one first: **"Wait: free"** (held until fees fall to about Z sat/vB, with no number of days) or **"Pay Y sats now"** (the exact amount). Y is refused above a quarter of the payout. The app never pays a holder by itself.
- **The log:** every hold, every change in a hold, the person's choice and its end are entries under a new **Security** filter in Activity. They contain txids, amounts, rates and server names, and never a secret.
- **One shared pattern** covers every known attack: a payout held up, an old state published, a transaction pushed out again and again, and servers that disagree. Every one has the same four lines, the same placement, the same log and the same "resolved" message.

---

## 1. The two situations, in plain words

At the end date your share of a factory is paid to you by a **payout**: a transaction signed in advance. Your host pre-paid a small fee on it (R, by default 2 sat/vB). There is no deadline after the end date. A late payout costs you **time, never your balance**.

**Situation A: fees are high.** Many people are paying fees above what your payout carries, so miners take theirs first. Gazpacho can add a fee from the payout itself to jump the queue. The fee help decides how much it may add without asking you. Nobody is attacking you.

**Situation B: someone is holding your payout up.** Someone sends a transaction that sits in the way of yours. Either it competes for the same coins (the host's next tree transaction, or its own version of your channel), or it hangs off your payout at a low fee so that yours cannot be replaced cheaply. Holding costs them little or nothing until fees fall. They cannot take your balance: when the hold ends you are paid at least what you are owed. Gazpacho **never** outbids a holder by itself (owner decision 2). You choose: wait for free, or pay to end it now.

Everything in this design comes from keeping these two apart. A person who sees red alerts for ordinary high fees learns to ignore red alerts.

---

## 2. The setting

### 2.1 Where it lives, and how it reads

**Settings, Wallet, "Spending by the app"**, a group of three lines:

| Line | Reads, by default |
|---|---|
| Routing limit (exists in concept H) | Most I pay to route one payment: 0.5% |
| Automatic-spend cap (`local-api.md` 19.2, exists) | Most the app spends by itself at once: 10,000 sats |
| **Fee help for payouts (new)** | **Normal · at most 10,000 sats on your 100,000-sat payout** |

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
- "**Fee help works only while Gazpacho is running.** If it is closed at the end date, your tower sends the payout with the fee your host pre-paid, and fee help starts when you open Gazpacho."
- "**Fee help never pays someone who is holding up your payout.** That is always your choice."
- "**What it adds comes out of that payout**, never from your other money."

The chosen preset is saved at once (kind B, a setting change). It writes a `settings_changed` entry that names the old and new preset and the numbers each sets.

### 2.3 Advanced: "Set my own limits"

A link at the bottom of the sheet, never on the main settings page. It opens the four numbers every preset sets, filled with the current preset's values, as concept H's conditions page does ("change any number and the preset becomes Custom"):

| Row | Reads | Bound (fixed) |
|---|---|---|
| Share | Never more than **10** % of a payout | 1 to 25 (rule iv's 25% is the ceiling, `exit.md` 6.4a) |
| Sat limit | Never more than **10,000** sats on one payout | 1 and up; the automatic-spend cap still asks above its value |
| Rate ceiling | Stop raising above **50** sat/vB | 2 and up |
| Wait | Wait **3** blocks (about 30 minutes) before adding anything | 1 to 144 |

Under the form a live line restates the result for this person: "**On your 100,000-sat payout: at most 10,000 sats. Your share binds first.**" The person can see which number is doing the work, without any simulator. "Back to a preset" restores the four numbers of a named preset. Values outside their bounds cannot be typed: the field stops at the bound and says why ("25% is the most Gazpacho will ever add by itself"). **D-uxfee-5.**

### 2.4 What each preset does, step by step (for the build)

Under a preset (share p, sat limit S, ceiling c, wait N), as in the fee study section 1:
1. At the end date the payout goes out with its anchor-only child (fixed at signing, never refused, FC-0). The wallet or the tower sends it.
2. **Off:** nothing more. After N_off = 3 blocks unconfirmed, the wallet asks (4.3).
3. **Low, Normal, High, Custom:** after N blocks unconfirmed, the wallet bids min(o(min(r, c)), p·A, S). It repeats every N blocks while unconfirmed, never below the highest it has signed (H, option (a) of D-solospec-13 while that question is open). If it is at its limit and still unconfirmed after N more blocks, it says "waiting at your limit" (4.2).
4. **A live hold stops automatic raises** (owner decision 2). Section 11, item S1, names the spec edit this needs.
5. Raises happen only while the wallet runs, so the tower and the locked watcher never raise.

---

## 3. One alert pattern for every known attack

### 3.1 The pattern

Every known attack (section 9 lists them) produces the same four things, in the same order, written in the same journal batch as the record of its detection:

1. **A log entry** in Activity, under the **Security** filter (section 7), with a saved copy that never changes.
2. **An attention item** at the tier the spec gives it. For an attack this is `at_risk`: it stays in the strip on every screen until it ends.
3. **A notification**, if the person allowed notifications. Its text is safe for a locked screen (3.3).
4. **A detail screen built on four lines**, always in this order:
   - **What happened**, in one sentence, naming the likely culprit only as far as the evidence goes.
   - **Your money**: "Your balance is safe" when it is, or what is at risk, with the amount and the deadline.
   - **What Gazpacho is doing by itself**, or "Nothing: it waits for you".
   - **What you can do**: the choices, the free one first, each with its exact cost.

   A folded "Details" section below them holds the evidence: the txids, the servers that agreed, the rates and the heights.

When the attack ends, there are three more:
5. **A "resolved" message** (tier `heads_up`, told once): what ended it, what it cost the attacker if known, and what it cost the person.
6. **A closing log entry.**
7. **A notification**, if the start was notified.

### 3.2 Colour and placement

| What | Tier (spec) | Colour | Where |
|---|---|---|---|
| Money at risk with a deadline (an old state not yet answered and confirmed) | `at_risk` | **tomato** (red) | strip on every screen |
| Attack, balance safe (a hold; an old state answered and confirmed; repeated push-outs) | `at_risk` until it ends, or until seen | **gold**, with a shield mark | strip on every screen |
| Something to decide, no attack (waiting for fees: Off asking, or at the limit) | `important` (proposed code, 11) | **blue** | Home and the factory card |
| Resolved, or one server alone reports something | `heads_up` | green or grey | Home, told once |
| Everything | `record` | none | Activity |

Concept H draws every `at_risk` item in tomato. This design keeps the tier, because a hold must stay visible on every screen until it ends. It draws an attack that cannot take money in **gold**, and keeps tomato for "money at risk". Otherwise a calm sentence ("your balance is safe") sits in an alarm colour, and the next real alarm is weaker. **D-uxfee-6.**

### 3.3 Notifications

UX-S7 (proposed) says a notification names no amount, address, factory or host, because it can show on a locked screen. This design keeps that rule and names **the kind** of event, so that a person can tell an attack from a question without opening the app:

| Event | Notification |
|---|---|
| A hold starts | "Gazpacho: someone is holding up a payout. Your balance is safe. Open Gazpacho to choose." |
| A hold changes so that the person must decide again (the holder raised its pin past the amount the person confirmed; ending it became possible after being impossible) | "Gazpacho: a held payout needs your choice again." |
| A hold ends | "Gazpacho: your held payout came through." |
| Off asks, or fee help waits at its limit for the first time | "Gazpacho: a payout is waiting for lower fees. Open to choose." |
| An old state was published | "Gazpacho: your host published an old state. Open Gazpacho now." (tomato while unanswered) |
| One server alone reports a hold; a fee raise; a payout through with no problem | none |

**No repeats while nothing changes.** There is one notification at the start, one at each change that needs a new answer, and one at the end. The strip carries the item in between. A daily reminder would teach the person that the alert is noise, and waiting costs nothing. **D-uxfee-7.**

---

## 4. When fees are high (not an attack)

This is the payout's own detail screen, reached from the Home card "Your payout" or from the factory. Its states:

### 4.1 W1: fee help is working (Low, Normal, High)

> **Your payout is on its way**
> 100,000 sats · sent at block 905,112 (about 40 minutes ago)
> Fees are higher than the fee your host pre-paid, so Gazpacho added **2,572 sats** from the payout (Fee help: Normal). It should go through in the next few blocks.
> You will receive about **97,428 sats**.

Tier `record` (no item, no notification), plus an Activity entry `fee_bumped` (exists, 19.2).

### 4.2 W2: waiting at the limit

> **Your payout is waiting for lower fees**
> Fees are about **60 sat/vB** now. Your fee help (Normal) stops at **10,000 sats**, which gets through at about 43 sat/vB.
> Nobody is doing anything wrong, and your balance is safe. The payout goes through by itself when fees fall to about 43.
> **Wait: free** · **Pay 13,852 sats now** · Change fee help

Tier `important`, blue, on Home and the factory. One notification the first time the payout reaches this state (3.3). "Pay now" opens the same confirm as a hold (5.5), with the plain text "This replaces Gazpacho's last try (10,000 sats)". **This needs an API call that does not exist** (11, item S3).

### 4.3 W3: Off, one try done, asking

> **Your payout is waiting: what would you like to do?**
> Gazpacho sent your payout once, with the fee your host pre-paid (2 sat/vB). Fees are about 12 sat/vB now, so it is waiting.
> - **Wait: free.** It goes through by itself when fees fall back near 2 sat/vB. From past fees, payouts like this went through within a day 6 times in 10, and within a week 7 in 10.
> - **Pay 2,572 sats now** from the payout. It should go through within a few blocks.
> - **Turn on fee help (Normal)** for this and later payouts: at most 10,000 sats.

Same tier and notification as W2. A time estimate is allowed here, unlike under a hold: it is a statement about market fees, which history describes. A hold depends on what the holder does, which history cannot tell.

### 4.4 W4: above a quarter of the payout

> Fees are so high that even a quarter of this payout (25,000 sats) would not get it through now. Gazpacho waits, at no cost to your balance.

"Pay now" is not offered. That is the 25% rule, `exit.md` 6.4a, the second bullet of step 3.

### 4.5 The end

"**Your payout came through.** 97,428 sats arrived in block 905,121. Gazpacho added 2,572 sats in fees." Tier `heads_up` (as `paid_at_end_date`, which exists).

---

## 5. When someone holds a payout up (an attack)

### 5.1 Detection

Detection is always on: no setting turns it off (owner decision 1). A hold is **live** when, at the tip, **at least two of the wallet's own fee servers report the same conflicting transaction** (6.4a step 3). There are two kinds:
- a **competitor**: a spend of the same coins (the host's next tree transaction, or at the channel output the host's commitment);
- an **occupant**: a child on the payout whose package does not get it mined at r, or any conflict that stays unmined for 2 blocks (the stuck rule).

At that moment, in one batch: `payout_hold` is first written (journal 9.1), the Activity entry `payout_held` is made (7), the item `exit_payout_held` (at_risk) is raised, and automatic raises on that payout stop. Then the notification goes out.

### 5.2 The strip, on every screen

> 🛡 **Someone is holding up your payout. Your balance is safe.** · See choices

Gold. With several payouts held: "Someone is holding up 2 payouts. Your balance is safe." The words "attack" and "stolen" do not appear here. The detail screen says what is going on, and "attack" stays in Activity's filter name only. **D-uxfee-8.**

### 5.3 The detail screen

> **Someone is holding up your payout**
> Your 100,000-sat payout from Tomato Garden's factory is stuck behind a transaction someone sent on purpose.
>
> **Your balance is safe.** Nobody can take it. When the hold ends you get your payout, less a normal fee at that time.
>
> **Gazpacho is not paying the holder.** It keeps your payout ready and watches every block.
>
> **Your choices**
> - **Wait: free.** Held until fees fall to about **3 sat/vB** (they are about 12 now). That may take hours or weeks: nobody can say. You would get about **99,543 sats**.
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
| Stuck (an adequate-looking conflict, unmined for 2 blocks) | "**We can't tell who.** A transaction in the way of your payout has not been mined for 2 blocks, although its fee looks high enough." |

**"What it costs them"**: "Holding costs them nothing while their transaction waits. When fees fall to about 3 sat/vB it is mined, and they pay its fee, about 3,500 sats. Your payout then goes through." For a competitor that confirms, it adds what happens next (5.8).

**"Details"**: the payout txid; the conflicting txid(s); "Reported by **2 of your 3 servers**: Blockstream-style server A, server B" (names as configured); Z; Y as each server values it ("Y is the second highest"); the automatic most already signed (H); the highest amount confirmed by the person; since block N.

**Variants:**
- **Y above a quarter of the payout:** "Ending it now would cost **28,949 sats**, more than a quarter of this payout (25,000). Gazpacho won't spend that much on one payout. Waiting costs you nothing." The pay button is absent.
- **Fewer than two fee servers answered (Y unknown):** "Gazpacho can't work out the exact cost right now: fewer than two of your fee servers answered. You can wait, or choose an amount up to 25,000 sats yourself." The amount field is plain, with the limit shown. Waiting is still first.
- **The holder raised its pin above the amount you confirmed:** a gold box at the top: "The holder raised their fee after you paid 13,778. To end the hold now costs **19,600**. Your earlier payment may still be mined instead." The choices follow. This is the only case that re-notifies during a hold.

### 5.4 If the person does nothing

The hold continues. Nothing is spent. The strip stays on every screen. When fees fall to about Z, the holder's transaction is mined or dropped and the payout goes through (5.7). No reminder repeats (D-uxfee-7). Activity shows the hold as "ongoing since block N". If the wallet is closed, the tower keeps the payout in the mempools (it rebroadcasts the pre-signed transactions), and the person sees the current state when they next open Gazpacho.

### 5.5 Paying now: the confirm

> **Pay 13,778 sats to end the hold?**
> From your 100,000-sat payout. You would receive **86,222 sats**.
> - This may prove unnecessary if the holder gives up soon.
> - An earlier fee try of Gazpacho's may be mined instead; then this payment is not made.
> - If the holder raises their fee again, Gazpacho asks you again. It never pays more by itself.
>
> Passphrase [________]
> **Pay 13,778 sats** · Keep waiting

This is kind A (4.8): the exact amount is on the button, then the passphrase. The preview expires at the next block. If the new block changes Y, the screen refreshes and says "The cost changed to 14,010 sats with the new block". It never confirms a stale number. Errors are in plain words: `not_held` → "The hold just ended by itself. Nothing was spent."; `preview_expired` → the refresh above.

### 5.6 After paying

> **Payment sent: 13,778 sats to end the hold.** Waiting for the next block.

The strip stays gold until the payout confirms, reading "Ending the hold: waiting for a block". An Activity entry `hold_paid` is written (who_decided `you`) in the batch with `exit_spend` (`what` 5).

### 5.7 How it ends: the "resolved" message

| Ending | Message (tier `heads_up`, told once; notification as 3.3) |
|---|---|
| Payout confirmed after waiting | "**Your payout came through.** 99,543 sats arrived in block 905,700. Someone held it up for 2 days 3 hours; it cost you nothing extra." |
| Payout confirmed after paying | "**Your payout came through.** 86,222 sats arrived in block 905,140. You paid 13,778 sats to end a hold that started at block 905,120." |
| A tree competitor confirmed | "**The hold ended: your host's transaction was mined instead.** Gazpacho now pays you out from the next step of the tree. Nothing is lost; it may take a little longer." The flow continues one level down, under the same fee help and the same detection. |
| The host's commitment confirmed | "**The hold ended: your host closed your channel instead.** You received 99,100 sats (what you were owed, less its fee) in block 905,300." (b, `gz_xe_set_owed`; until b is known: "You received what that close pays you. Gazpacho is checking the amount.") |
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

**One server keeps doing it.** After the same server has been alone 3 times across different tips or payouts, a `recommended` item says: "Server C often reports things your other servers don't see. It may be wrong or lying. Consider replacing it." It links to Settings, Connections. This is a hint about the server list, never about the host. **D-uxfee-10.**

**Two servers lie together.** The wallet cannot tell. The damage is bounded: nothing is ever paid automatically against a hold, and a payment needs the person's exact confirm, at most 25% of the payout. The Details always say which servers agreed and how many were asked ("2 of 3"), so a person whose two servers share an operator can see it. The wallet already requires servers of different operators for pushing (5.4 rule 1).

**Servers that hide a conflict.** No hold is shown, and the payout simply does not confirm though fees look low enough. After the stuck rule's 2 blocks this is reported (with two servers) as a stuck hold. Before that it is the fee-wait screen. The doc does not claim more.

---

## 7. The log

### 7.1 Where

**Activity**, with a new filter **Security** beside All / Payments / By the app / Refusals. Security holds every entry of the known attacks (section 9) and of server disagreements. The Home card "What the app will do by itself" links to it ("Security: 1 hold this month"). **D-uxfee-11.**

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

The list row reads: "🛡 Payout held up · Tomato Garden · since block 905,120 · ongoing" (later: "· ended after 2 days, cost you nothing"). Tapping it opens the entry with its four lines, frozen as they were, and the Details. A hold with several entries (seen, changed, paid, ended) is shown as one row with a short timeline, like a payment's steps.

---

## 8. Edge cases

### 8.1 The wallet is offline at the end date

- The tower (or the locked watcher) publishes the payout with its pre-signed anchor-only child. Neither raises fees: raises happen only while the wallet runs (owner decision 2). Neither can reach the person, since there is no push channel to a phone yet (UX-D7).
- **On the next open**, the "While Gazpacho was closed" summary (SC-16) leads with the payout: "Your tower sent your payout at the end date (block 904,980)." Then comes whichever is true:
  - it confirmed ("97,900 sats arrived in block …");
  - it waits for fees (W2 or W3, and fee help starts now);
  - it is held. The full hold alert is raised at that moment, with the notification. The log entry says "first seen when you opened Gazpacho on Mon 11 Jan, 08:14; the servers' view cannot say when it began". The holder's txid, Z and Y are as of now.
- A locked watcher that sees a conflict writes its entry `written_while_locked` ("Reported while locked, not yet checked", automation policy 1.3), and the wallet confirms it against two servers at unlock.

### 8.2 A coinless member

Every extra fee in this design comes **out of the payout**, never from on-chain coins, so a member with no coin of their own uses fee help and "pay now" exactly as anyone else does. The screens say "from the payout" every time. What a coinless member who is away can suffer is the free hold (6.4a, "What a coinless person who is away can still suffer"). It is said once, at joining (SC-13 gains: "If someone holds up your payout while you're away, it can wait until fees fall. It is never lost."), and once on the hold screen's "What it costs them" fold. Paying a hold from an outside coin or the opt-in reserve (#295 4.3d) is not in 16.3a. It is offered here as [OPTIONS] for later. **D-uxfee-13.**

### 8.3 A payout above the 25% reach

There are two cases, both stated in sats:
- **Fee wait** (W4): "Even a quarter of this payout (25,000 sats) wouldn't get it through at today's fees. It waits for fees to fall, at no cost to your balance."
- **Hold, Y above 25%:** "Ending it now would cost 28,949 sats, more than a quarter of this payout. Waiting costs you nothing." The hold alert stays as it is, with no pay button. If later blocks bring Y under the limit, the item changes and notifies once ("can be ended now for 21,300").

For a *small* payout the 25% bind comes early (a 20,000-sat payout can never pay more than 5,000). The fee help sheet already shows this in sats, so the person is not surprised later.

### 8.4 Several payouts at once

Several factories, or two levels of one path:
- **One strip line with a count**: "Someone is holding up 2 payouts. Your balance is safe."
- **A list screen** ("Held payouts"), one row per payout: factory, amount, kind of hold, "wait: free" or "pay Y". Each row opens its own detail and its own confirm. There is no "pay all": each confirm is an exact amount on one payout (16.3a takes one `payout_txid`). Summing several Ys under one passphrase hides what each one buys. **D-uxfee-14.**
- **One notification** for holds that start within the same block. Later starts each notify.
- **Fee waits** are grouped the same way on Home ("2 payouts waiting for lower fees").

### 8.5 The host's commitment as a competitor that pays the member b

The case is 6.4a N-L4: at the channel output, the host's commitment pays the member b. Once b is known and b ≥ (the channel payout's member output − o(r)), the wallet does not bid against it and lets it confirm.

**Decision (D-uxfee-15):** this is **not shown as an attack while it is moving**, but it is never silent:
- it gets an Activity entry `host_close_instead` (Security filter, because it is a conflict on a payout, and owner decision 1 wants every conflict on record);
- it gets a `heads_up` line, told once, green, with no notification: "Your host is closing your channel instead of your payout going through. It pays you 99,100 sats, about what your payout would. Nothing to do.";
- **it escalates to the full hold alert** if that commitment stays unmined for 2 blocks with two servers reporting it (the stuck rule). A host that sends a fair close and then leaves it stuck at a low fee *is* holding the payout. The hold screen then says: "Your host's own close would pay you 99,100 sats, but it is stuck at a low fee." The choices are as usual.

Why: the person loses nothing. The host's commitment is how a channel normally closes on chain, and an alarm there would teach people to ignore alarms. A stuck one is a hold in effect, so it gets the hold's treatment. Until b is known, the commitment is treated as any competitor (6.4a: "until b is told it bids as above") and shown as a hold. The wording names the host, because only the host can send it.

### 8.6 Restore, and a second device

A restored wallet reads `payout_hold` back (journal 9.1): Z, H and any confirmed choice. The hold alert reappears with "Gazpacho was restored; this hold was already known". A recorded choice is neither asked again nor spent twice (16.3a).

---

## 9. The same pattern for the other known attacks

The four lines of 3.1 applied to each known attack. Wording for old states is SC-17's, recast into the pattern.

| Attack | What happened | Your money | What Gazpacho is doing | What you can do | Tier · colour | Log (Security) |
|---|---|---|---|---|---|---|
| **Payout held** (6.4a) | "Someone is holding up your payout" | "Your balance is safe" | "Not paying the holder; watching every block" | Wait: free / Pay Y now | at_risk · gold | `payout_held` … `payout_hold_ended` |
| **Old state published, being answered** (`old_state_answered`, SC-17) | "Your host published an old state of your channel" | "**At risk until the answer confirms**: 99,050 sats, before block 905,300 (about 6 hours)" | "Answering it: sent, waiting for a confirmation" | "Keep Gazpacho running" | at_risk · **tomato** | `old_state_answered` |
| **Old state answered and confirmed** | same | "Safe: you received 99,050 sats in block …" | "Done. Gazpacho will not join this host's lobbies again" | nothing | at_risk until seen · gold | same entry, outcome added; `host_caught_cheating` |
| **Pushed out again and again** (replacement cycling, `exit.md` CYC; 5.4 rule 3) | "Someone keeps pushing your [payout / payment claim] out of the queue" | "Your balance is safe" (payout) or "**At risk**: N sats, before block …" (a claim with a deadline) | "Sending it again each time, at no extra cost" | nothing, or "Keep Gazpacho running" before a deadline | gold, or tomato with a deadline | `pushed_out` (proposed) |
| **Servers disagree** (`chain_disagree`, exists) | "Your servers disagree about the chain" | "Nothing moves while they disagree" | "Waiting until two operators agree" | Check Connections | at_risk · gold | `servers_disagree` (proposed) |

**Pushed out: when it counts as an attack** (D-uxfee-16). One eviction can be ordinary mempool churn, and 5.4 rule 3 says a false eviction report costs nothing. Every seen eviction is therefore logged (`record`, Security filter). The alert is raised when the same transaction is evicted **twice**, with two servers reporting each eviction. The same two-server rule as holds is used, so that one server cannot raise it.

A design-2 payout's cycling and its hold are distinct: cycling pushes the payout out, while a hold sits in its way. When both happen, one strip line ("Someone is holding up your payout") covers them, and the Details list both.

---

## 10. The screen list (the mockup)

`docs/ux/mockups/payout-fee-help.html`: one self-contained page with phone-sized frames side by side, and a switcher that shows all frames, one flow, or one screen. Its two scenario controls (the payout size: 20,000, 100,000 or 1,000,000 sats; the selected preset) change the numbers on the setting screens.

| Id | Screen | Section |
|---|---|---|
| S1 | Settings, Wallet: the "Spending by the app" group with "Fee help for payouts: Normal" | 2.1 |
| S2 | The fee help sheet: four presets, promises in sats on this payout | 2.2 |
| S3 | "Set my own limits" (Custom) | 2.3 |
| S4 | Factory card: "What the app will do by itself" with the payout line | 2.1 |
| F1 | Fee wait W1: fee help working | 4.1 |
| F2 | Fee wait W2: waiting at the limit | 4.2 |
| F3 | Fee wait W3: Off, asking | 4.3 |
| F4 | Payout came through (no hold) | 4.5 |
| N1 | Notifications on a locked screen: hold, ask, resolved | 3.3 |
| H1 | Home with the hold in the strip (gold) | 5.2 |
| H2 | Hold detail: occupant, Y possible | 5.3 |
| H3 | Hold detail: the host's commitment (competitor), with the folds open | 5.3 |
| H4 | Hold detail: Y above a quarter (cannot be ended now) | 5.3, 8.3 |
| H5 | Hold detail: no fee estimate (choose an amount) | 5.3 |
| H6 | Pay now: the confirm | 5.5 |
| H7 | Paid, waiting for a block | 5.6 |
| H8 | The holder raised its fee: asked again | 5.3 |
| H9 | Resolved: came through after waiting | 5.7 |
| H10 | Resolved: the host's transaction mined instead | 5.7 |
| E1 | One server alone reports a hold | 6 |
| E2 | Several payouts held: the list | 8.4 |
| E3 | The host closes your channel instead (pays b) | 8.5 |
| E4 | Opened after being closed at the end date | 8.1 |
| L1 | Activity, Security filter | 7 |
| L2 | A hold's log entry | 7.2 |
| P1 | The shared pattern applied to an old state (consistency) | 9 |

---

## 11. What building it needs (proposed spec edits, not made here)

Each item is a SAFE-lane change of its own, for the owner and the spec's owners. This PR makes none of them.

- **S1. Stop automatic raises during a live hold** (owner decision 2; fee study D-feestudy-6). `exit.md` 6.4a step 3 today lets the automatic child bid up to L against any contest. It should read: while a hold is live (`exit_payout_held` raised), the wallet signs no new automatic child on that payout, keeps pushing the highest it already holds (H), and spends more only by 16.3a.
- **S2. The fee help setting** in `local-api.md` (Settings, Wallet): `payout_fee_help: { "preset": "off"|"low"|"normal"|"high"|"custom", "share_pct", "limit_sat", "ceiling_sat_vb", "wait_blocks" }`, kind B, a `settings_changed` entry. The exit engine's L becomes min(L, the preset's limit), as the fee study's L_preset says. Off makes no automatic child; after 3 blocks it raises the ask.
- **S3. "Pay now" without a hold** (W2, W3). 16.3a refuses `not_held`. A sibling pair `POST …/exit/raise/preview` and `POST …/exit/raise` is needed: the same confirm, Y = o(r) at the moment, at most 25%, recorded as `exit_spend` with a new `what` value. Without it, W2 and W3 can only offer "wait" and "change fee help".
- **S4. Attention code `payout_waiting_for_fees`** (`important`; params `factory_id`, `payout_txid`, `reason`: `off_asking`, `at_limit` or `above_quarter`, `estimate_sat_vb`, `pay_now_sat`).
- **S5. Activity kinds** of 7.2 (`payout_held`, `payout_hold_changed`, `hold_paid`, `payout_hold_ended`, `payout_hold_unconfirmed`, `payout_waiting`, `host_close_instead`, `pushed_out`, `servers_disagree`) and the `show=security` filter. No journal record number is taken here: the entries ride in the batches of `payout_hold` and `exit_spend`, as 19.2's entries do. Whoever specifies them takes the numbers then, after the usual `git grep` across branches.
- **S6. `exit_payout_held` params**: add `servers_agreed` and `servers_asked` (counts and names) for the Details. Also add a `stuck` contest value, or the screen cannot word the stuck case.
- **S7. The notification texts of 3.3** as the program's own (UX-S7 is still a proposal). They add the event's kind to the generic text.
- **S8. The pushed-out threshold** of section 9 (D-uxfee-16), in `exit.md` 5.4.

---

## 12. Decisions

Each is tentative, for the owner. The coordinator adds register rows.

- `D-uxfee-1 [OPTIONS] Where the fee help lives — owner: a wallet setting — options: (a) Settings, Wallet only; (b) per factory; (c) Settings, Wallet, repeated read-only on each factory's "What the app will do by itself" and on the join screen — choice: (c); one setting as the owner asked, seen where the payout is — revisit if people ask for per-factory settings.`
- `D-uxfee-2 [OPTIONS] Which payout the promises describe — options: a percentage only; an example payout; the person's own payouts — choice: the person's largest payout, with each payout listed under the cards; an example of 100,000 sats only when there is no factory — revisit with screen tests.`
- `D-uxfee-3 [OPTIONS] How time is promised — options: no odds ("usually"); odds from 2024–2026; both periods side by side — choice: "N in 10 payouts like yours" from 2024–2026 on the card, the harder years since 2017 behind "More about these numbers"; a hold never gets a time (16.3a) — revisit when block-by-block data replaces the coarse series.`
- `D-uxfee-4 [OPTIONS] A preset above the automatic-spend cap (19.2, default 10,000) — options: (a) show both, effective worst = the lower, asks above the cap; (b) choosing the preset raises the cap; (c) payouts exempt from the cap — choice: (a); (b) loosens a ceiling automatically (automation policy 1.6) and (c) loosens a check — revisit with the owner's figure for the cap (D-feecap-1). Since 2026-12-21 (owner) Normal's sat limit is 10,000, the cap's default, so only High and Custom limits can reach above it.`
- `D-uxfee-5 [OPTIONS] Advanced limits — options: hidden behind a link; on the main sheet; none — choice: a link at the bottom of the sheet, four fields with fixed bounds (share ≤ 25%), and a live line naming which number binds; concept H's preset-becomes-Custom pattern — revisit if nobody uses them (then remove).`
- `D-uxfee-6 [DEVIATION] Colour of an attack that cannot take money — concept H draws every at_risk item in tomato — options: tomato for all at_risk; gold for "attack, balance safe" and tomato for "money at risk" — choice: gold, tier unchanged; red next to "your balance is safe" contradicts itself and wears out the real alarm — revisit with concept H's owner.`
- `D-uxfee-7 [OPTIONS] Notification repeats during a hold — options: none after the first; daily; at each change that needs a new answer — choice: at the start, at a change that needs a new answer (the holder above the confirmed amount; Y now possible), and at the end; waiting costs nothing, so nagging only teaches people to ignore alerts — revisit after signet users.`
- `D-uxfee-8 [OPTIONS] The word "attack" — options: "attack" in alerts; "holding up" in alerts and "Security" as the filter — choice: the latter; it says what happened without alarm, and the filter groups it with the other attacks — revisit with screen tests.`
- `D-uxfee-9 [OPTIONS] Naming the holder — options: never name; always "your host"; by evidence — choice: by evidence: "your host" for its commitment (only it can send it), "most likely your host" for a tree transaction, "we can't tell" for an occupant or a stuck conflict — revisit if the host's tree transactions become distinguishable.`
- `D-uxfee-10 [OPTIONS] A lone server's report — spec: no hold (6.4a N-M1); owner: always detected — options: silent; log only; log + quiet heads_up; full alert — choice: log + a grey heads_up line once, no notification, no pay button; after the same server is alone 3 times, a recommended item to replace it — revisit the "3".`
- `D-uxfee-11 [OPTIONS] Where the security log lives — options: a separate security screen; a Security filter in Activity — choice: the filter; one history, as concept H has; linked from the Home card — revisit if it grows.`
- `D-uxfee-12 [OPTIONS] What a hold entry records — choice: time, height, factory, payout txid and kind, contest, conflicting txids, Z, Y, the 25% limit, servers asked and agreed, H, the person's choice and the outcome; never keys, words, passphrase, signatures, preimages or credentials — revisit when S5 is specified.`
- `D-uxfee-13 [OPTIONS] Paying a hold from outside the payout (a coin of one's own, the reserve, #295 4.3d) — options: payout only (16.3a today); also an outside coin — choice: payout only now; an outside coin later, as an option on the same confirm — revisit with the reserve's design.`
- `D-uxfee-14 [OPTIONS] Several held payouts — options: pay all at once; one confirm each — choice: one confirm each, one strip line with a count, one list; 16.3a takes one payout per call and a sum hides what each payment buys — revisit if people hold many factories.`
- `D-uxfee-15 [OPTIONS] The host's commitment that pays b ≥ the payout less o(r) — options: full hold alert; nothing; log + quiet heads_up, escalating to a hold if stuck 2 blocks — choice: the last; the person loses nothing and it is how channels normally close, but a stuck one is a hold in effect; until b is known it is shown as a hold — revisit with the owner's reading of decision 1 ("every known attack").`
- `D-uxfee-16 [OPTIONS] When repeated push-outs count as an attack — options: every eviction; two evictions of the same transaction reported by two servers; never — choice: every eviction logged, the alert at the second eviction with two servers each time — revisit with the cycling tests (exit.md CYC).`
- `D-uxfee-17 [UNCLEAR] "Pay now" while only waiting for fees — 16.3a refuses without a live hold — options: offer it (needs S3); offer only "wait" and "change fee help" — choice: designed with S3, flagged; the mockup shows it — revisit when S3 is decided.`
- `D-uxfee-18 [UNCLEAR] Off's "then ask" timing — options: ask at once when the first try is not mined in the next block; after 3 blocks; after 6 — choice: after 3 blocks (Normal's wait), so a brief rise does not ask — revisit with block-by-block data (D-feestudy-4).`
- `D-uxfee-19 [UNCLEAR] Normal's odds on a 1,000,000-sat payout after the sat limit fell to 10,000 (owner, 2026-12-21) — the fee study's figures for that payout were replayed with 12,000, where Normal's worst was 11,502 (its 50 sat/vB ceiling) — options: (a) keep the 12,000 replay's odds with the worst shown as 10,000; (b) re-run the replay at 10,000 before showing odds for payouts above 100,000 — choice: (a) in the mockup, labelled; the limit binds only on payouts above 100,000 sats and only in the few blocks above about 43 sat/vB, so the odds can only fall slightly — revisit when the fee study is re-run (D-feestudy-1).`
- `D-uxfee-20 [UNCLEAR] Normal at its full 10,000 against the 10,000 cap — the cap judges the package (the payout's pre-paid fee plus the child, feecap.h FC-1), so a full Normal bid is a few hundred sats over and is asked — options: (a) keep, and word the card without a cap note (the ask comes as its own question); (b) word Normal's card "asks first at its limit"; (c) Normal's sats = the cap less the payout's fee (a spec change) — choice: (a), the owner asked that the default's card lose the asks-first explanation; (c) is for the owner — revisit with D-feecap-1.`

Nothing here is milestone-only.

---

## 13. Questions for the owner

1. **Is gold right for "attack, balance safe"** (D-uxfee-6), with red kept for money at risk?
2. **The host's fair close** (D-uxfee-15): is a quiet message enough while it moves, with the full alert only if it sticks?
3. **"Pay now" when only fees are high** (D-uxfee-17): do you want it? It needs one new API pair (S3).
4. **Notifications name the kind of event** ("someone is holding up a payout") but nothing else (3.3). Is that acceptable on a locked phone or desktop, or should they read only "Gazpacho needs you"?
5. **Stop automatic raises during a hold** (S1) changes `exit.md` 6.4a. Shall a spec job make that edit?
