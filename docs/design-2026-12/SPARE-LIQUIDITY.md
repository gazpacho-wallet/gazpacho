# The spare: the host's liquidity in a leaf

Design note, 2026-12-13. **SAFE lane (docs and specs; it records a rule-changing owner decision). Not itself reviewed.** It is the single place that explains the leaf's spare output: what it is in the designer's model, why it matters, how it works, what it costs whom, and what Gazpacho builds and when. It records **owner decision OD-16 = (b)** of 2026-12-13 (section 6). The rules themselves stay in the specifications, which govern: `spec/terms.md` 4.2a (the spare's amount and the opt-in reserve), `spec/exit.md` 3.1 and 5.10 (the payouts and the exit cost), `spec/channel.md` 7.2 (the reserve's check). Where this note and a specification differ, the specification wins and this note is corrected.

**Fix round 1 (2026-12-13; reviews revsda and revsdb, both NACK, no High).** The opt-in reserve is now **per leaf** (C_leaf, the same 2,337 sat at 10 sat/vB at 4, 23 and 64 members), with the whole-factory figure C_factory shown at join and never reserved (revsda M1, D-sparedoc-10); it is declared in `join` and refused there before anything is signed (revsdb M1, D-sparedoc-12); `spec/channel.md` 7.2 and `docs/SLICE-2-PLAN.md` restated (revsdb M2); the leaf release moved to Slice 4b (revsda M3); the owner's decision separated from the builder's specifics (L1, L2); section 1's "fee reserve" bullet relabelled as Gazpacho's reading, since the posts do not say it (revsda L2); 1143/26:18 and 1242/1:386 quoted in full (revsda L3, nit); scope, old channels, privacy, pins and the host's stake per state stated (revsda L4 to L6, revsdb L3); citations corrected (revsdb L1; 1242/2:273-274; C-7).

**The owner's words (2026-12-13):** "start with b, put the spare language on the roadmap and document why it is an important feature and all the info from the designer and how it all works, documenting in full and linking to new docs on this in other docs where applicable so we don't miss anything."

**Marks.** **[S]** the designer's own words, cited as topic/post:line of the raw post (`https://delvingbitcoin.org/raw/<topic>/<post>`, fetched 2026-12-13 and identical to the copies read on 2026-12-07, `SOURCES.md`); **[R]** reasoning or arithmetic done here; **[X]** computed and asserted by `tools/spec-vectors.py` section AS ("OD-16"). Amounts use **T1-4**: 4 members, `channel_sat` 100,000, depth 2, spare rule 1, R = 0.1 sat/vB (100 sat/kvB), #215's kickoff payout in force, with the sizes of `DESIGN-2-BUILD.md` 1.4 (124 vB for a one-output step, 167 vB for a two-output step, 253 vB for the distribution transaction, 111 vB for a keyed child on the member's own output, 65 vB for the anchor-only child). **R** is the rate every pre-signed transaction carries, paid by the host from the funding; **r** is the market rate when something must confirm. "1, 10 and 50 sat/vB" are values of r.

## Contents

1. What the spare is, in the designer's model
2. Why it matters as a feature
3. How it works, step by step, with figures
4. One member per leaf (K = 1) against shared leaves (K > 1)
5. Spare rule 0 against spare rule 1
6. Owner decision OD-16: (b), and the opt-in reserve
7. Who pays, in every way a member leaves or is left
8. Risks, and what is deferred
9. What the designer says, cited
10. Where this is implemented or planned
11. Decisions, tagged

---

## 1. What the spare is, in the designer's model

The designer's leaf has, beside each client's channel with the host, one output owned in substance by the host: **the LSP liquidity stock**.

- **What it is.** "The 'LSP liquidity stock' is an amount that the LSP has inside the factory, which it can use to add more liquidity to the channels with `A` and `B`." [S 1242/1:173] Its script is `A&B&L or(L&CSV)`: every client of the leaf and the host together, or the host alone after a relative delay [S 1242/1:159-171].
- **What it is for: selling inbound liquidity.** The host is "in the business of selling liquidity" [S 1143/26:9]. Moving the host's money out of an existing channel to someone else would be a refund of liquidity already sold, so "the only way for the LSP to provide actual inbound liquidity is to lock up funds in an `L`-only output, effectively the "sales stock" of liquidity" [S 1242/1:929; also 1143/1:414]. "Our assumption is that the LSP always sells liquidity, and, once sold, does not ever take it back" [S 1242/1:447].
- **How a sale spends it.** In the pseudo-Spilman leaf a sale spends the stock once, into a new channel for the buyer and a change output that is the new, smaller stock. Old states are not replaced but extended: "instead of *replacing* old state, the mechanism *chains* new state on top of old state" [S 1242/1:500], and a client protects itself "by simply not co-signing a spend" of an output already spent [S 1242/1:525]. In the earlier Decker-Wattenhofer leaf the same rule reads: the scheme "forces the LSP to only spend each of the liquidity stock UTXOs at most once" [S 1143/16:121-122].
- **What it does at the timeout: it feeds the inversion.** Under the "inversion of timeout default", "timeouts are implemented as an `nLockTime`d transaction that distributes channels to sole control of clients, and LSP-unilateral `L` outputs are split among clients" [S 1242/1:615]. So a stock the host has not recovered by the timeout goes to the leaf's clients. That is what makes the inversion an incentive: "a way to force the LSP to handle unilateral closes and pay for them" [S 1143/26:9]; "the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes, or else it risks loss of all funds still locked in that part of the sub-tree" [S 1143/26:18].
- **What it does against old states: the poison and the burn.** In a timed (Decker-Wattenhofer) leaf, a replaced state's stock is "poisoned": a transaction splitting it among the clients is valid before the host's delay [S 1242/1:236-237]. In 1143/16 a 0-fee sale step the host will not bump is answered by a "burn" transaction whose "fee is effectively the entire value of the liquidity stock" [S 1143/16:259-266, :273-284].
- **As part of the host's coverage.** The designer sizes what the host stands to lose at the timeout, which he calls the deposit insurance coverage, as "the account limit plus a share of liquidity-in-stock" [S 1242/2:322-323]. **Gazpacho's reading [R], not the designer's words:** because the unrecovered stock is paid to the clients at the timeout, it is part of what a host loses by walking away, and so part of what makes forcing or closing (and paying the fees) the cheaper course. The designer never calls the stock a fee reserve. His separate "a little extra" (1242/2:255-258) is about making each *channel* larger than the account limit, not about the stock. The reserve he relies on is one clients impose on the host: "Assuming the LSP does not impose a minimum reserve, but the clients do impose a minimum reserve on the LSP, and the channels start with all funds owned by the LSP, then the LSP always has something to lose at the timeout" [S 1242/1:386].

**Gazpacho's word.** The specifications call this output **the spare** or the spare-liquidity output (`spec/exit.md` 3.1 "Leaf output 1"; `spec/terms.md` 4.2a). The import calls it the leaf stock (`l_stock`, `factory_set_leaf_stock`). They are the same thing.

## 2. Why it matters as a feature

1. **It is how a host earns, and how a member gets more receiving room without a new on-chain transaction.** A member that runs out of inbound liquidity buys more from the stock in its own leaf; the sale is off-chain and needs only that leaf's members (`docs/full-scope/02-liquidity-sales.md` 1). The designer shows it to the user as "upgrade account limit", which "is really just purchasing inbound liquidity from the LSP" [S 1242/2:158-163]. Without a stock the only ways to more room are a new factory (rotation, which waits for the next rung [R]) or an on-chain channel, whose added inbound liquidity costs more: "the cost of adding new inbound liquidity in an onchain channel is higher" [S 1242/2:548-549].
2. **It is shared capital.** In a shared leaf (K > 1) one stock serves several members, so the host locks less per member than it would by giving each a larger channel at creation. With one member it is pointless: "If there is only one client, such a construction is pointless, as all the money the LSP has in the construction can only go to that client" [S 1242/1:452].
3. **It is the host's stake at the end date.** Under design 2 whatever stock is left at E is paid to the leaf's members (`spec/exit.md` 3.1). A host that abandons a member loses it. A larger unsold stock is a stronger reason for the host to close, rotate or force out a member before E, paying the fees, rather than leaving the member to pay its own way out.
4. **It decides how much the host locks.** Rule 0 made the spare as large as the channel, so it roughly doubled the host's capital per member (section 5). Getting the spare's size right is a 49% saving in T1-4 at no loss to any member's principal.

## 3. How it works, step by step, with figures

### 3.1 Creation (every leaf today)

The host funds the whole tree. Each leaf transaction pays, in T1-4 at R = 0.1 sat/vB (`spec/terms.md` 4.2a, T8) [X]:

| Output | Amount | Who can spend it |
|---|---|---|
| 0, the channel | c = `channel_sat` + P(R) = 100,000 + 253 = **100,253** | Host and member together (the channel's commitments, `spec/channel.md`); at E the channel payout pays the member 100,000 |
| 1, the spare | S_min(R) = P(R) + 546 = **799** | Host and member together; the host alone after S_spare = 144 blocks of the leaf transaction; at E the spare payout pays the member 546 |
| 2, the anchor | 240 | Anyone (P2A) |

P(R) = ⌈R × 125 / 1000⌉ + 240 is the payout reserve: it pays the payout's own fee and anchor, so the payout pays its member the full amount at every rate. S_min is the smallest spare whose payout still pays 546 sat, the dust bound (#508). The spare's size at other values of R: 911 at R = 1 sat/vB, 2,036 at 10 sat/vB, 7,036 at 50 sat/vB [R: P(50,000) = 6,250 + 240]. **R is the host's choice and is paid from the funding; it is not the market rate.** A higher R makes every pre-signed transaction confirm alone at higher market rates, at the host's cost.

### 3.2 During the factory's life (K = 1, the first milestone)

Nothing touches the spare. The member's balance moves inside the channel; the spare stays in the leaf transaction, unpublished. The host's capital in it is idle (`spec/terms.md` 4.2a "Why").

### 3.3 A sale (K > 1, Slices 6a and 6b, not yet specified as code)

Worked from `docs/full-scope/02-liquidity-sales.md` 4 and `KICKOFF-PAYOUT.md` 4 (a), a leaf of members A and B with a stock of 200,000 at R = 0.1 sat/vB:

1. A asks for 150,000 of room and the host quotes a price (paid over Lightning, `02-liquidity-sales.md` C-7).
2. Every leaf signer (host, A, B) signs one sale step P₁ spending the stock S₀: a new channel for A of 150,000 + P(R) = 150,253, a change stock S₁, and a 240-sat anchor; fee 17 at R. S₁ = 200,000 − 150,253 − 17 − 240 = **49,490**.
3. P₁ is not published. A now has two channels. The stock S₀ is spent once only: every member refuses a second successor (`02-liquidity-sales.md` C-15).
4. At E, if nothing else happened, the payouts pay A both channels' capacities and each member a share of whatever stock is left (49,490 − 257 = 49,233 split two ways: 24,616 each; the odd satoshi goes to the payout's fee, as the payout rule does with a division's remainder) [R; KICKOFF-PAYOUT.md 4 (a)].

What it costs on chain: nothing while the factory runs. On a unilateral exit, each sale step is one more transaction: "unilateral exit cost is proportional to the number of updates" [S 1242/1:501]. Each 167-vB step costs the member, above R, **0, 2,763 and 13,883 sat** at 1, 10 and 50 sat/vB [X: AS, the bump of a 167-vB step].

### 3.4 Closing, rotation, forcing out, and E

- **A cooperative close or a rotation** spends the funding output in one transaction. The spare is not on chain at all; its value returns to the host's change (`spec/close.md` 3).
- **The host forces a member out before E** (H6, H-1): it publishes the member's path and leaf transaction, then sweeps the spare by its 144-block delay (`spec/exit.md` 4.4, `host_spare_by`). A rule-1 spare is small, so the host leaves it out of a sweep when its input costs more than it is worth: above about 9.5 sat/vB (`spec/terms.md` D-b03spec-11) [X].
- **E arrives and the host has done nothing.** With #215 the member sends the kickoff payout, which folds the channel, the spare and their pre-signed fees into one payment of **101,056** (101,309 − 13 − 240) [X]. If the host had already published the leaf transaction, the member sends the channel payout (100,000) and, when it is worth its fee, the spare payout (546).

## 4. One member per leaf (K = 1) against shared leaves (K > 1)

| | K = 1 (every leaf of the first milestone) | K > 1 (the real 1.0, Slices 6a and 6b) |
|---|---|---|
| Can the spare be sold? | No: its only possible buyer already owns the whole leaf's liquidity [S 1242/1:452] | Yes, to any member of the leaf, one sale step at a time |
| Its size | S_min(R) exactly, a tree rule (`spec/terms.md` 4.2a, D-b03spec-3) | Host-chosen, a term or proposal value to be specified with sales (`02-liquidity-sales.md` C-13) |
| What it buys the host | Only a payout floor: the leaf keeps a payout on every L output [S 1242/1:615] | Sales revenue, and routing fees on the payments the room allows |
| The host's stake at E | Small: the kickoff payout's surplus above the capacity, 1,056 in T1-4 [X] | The member's coverage: its capacity plus its share of the unsold stock [S 1242/2:318-326] |
| The end-date payout of the leaf kickoff's output (#215) | Signed at creation; the payout invariant holds | **Not signed** as it stands: after a sale it pays the buyer less than it is owed (KICKOFF-PAYOUT 4 (a) "Irrevocable"; vector AC6 case 3). Replaced by coverage I1 and ordering I2 if the owner accepts OD-40 |
| The host's alone-path on the stock | 144-block CSV after the leaf transaction, whoever published it (the host forcing the member out, or the member leaving alone, U-1) | **None**: no script path on any stock output (`02-liquidity-sales.md` C-1); the host recovers unsold stock only by a signed step, rotation or close |
| Poison or burn | None (nothing is ever replaced) | None in 1.0 (C-2, C-3): chaining replaces replacement, so no old state needs a poison |

[MILESTONE-ONLY] MT-63, The spare at its minimum in every leaf (no liquidity stock to sell). Here: sections 3.2 and 4's K = 1 column: every first-milestone leaf keeps only S_min(R), and nothing sells it. Real 1.0: shared leaves (K > 1) carry a host-chosen stock sold as receiving room by chained sale steps, with no host-alone path on any stock output; K = 1 leaves keep S_min(R). Designed: `docs/full-scope/02-liquidity-sales.md` 4.

## 5. Spare rule 0 against spare rule 1

| | Rule 0, the half split | Rule 1, the minimum spare (B0-3) |
|---|---|---|
| Where | INTERIM trees; design-2 factories saved before rule 1 (MT-55) | Every new design-2 tree; a proposal names it in `round_propose` record 52 |
| The spare | Equal to the channel output: 100,253 in T1-4 | S_min(R) = 799 at R = 0.1 sat/vB |
| The tree's sizing | Top-down, equal shares, so a smaller subtree's leaves get more | Bottom-up, every output exactly what its subtree needs (SuperScalar's capacity mode, #495) |
| T1-4 funding | 804,835 | **407,019** (the host locks 397,816 less, 49%) [X] |
| T1-3 funding | 804,835 (member 1's channel 200,889) | 305,200 (every channel 100,253) [X] |
| Spare payout at E | 100,000 | 546 |
| The host's stake if it abandons a full-balance member | About 100,253 | About 1,056 with #215 (the kickoff payout's surplus) [X] |

Rule 1 is specified in `spec/terms.md` 4.2a; the member checks every amount byte for byte with two builders and refuses anything else. **B0-3's gate:** no rule-1 factory holds a member balance until the member holds #215's kickoff payout for its leaf, fully signed (`spec/terms.md` 4.2a "B0-3 gate condition"; `spec/safety-rule.md` 12). That gate is unchanged by OD-16.

## 6. Owner decision OD-16: (b), and the opt-in reserve

**The question.** Under rule 1 the spare no longer gives the host a large stake against abandoning a member. Should something else make the host pay for a K = 1 member's exit fees above R?

**The options** (as `spec/terms.md` D-b03spec-1 listed them, restated with #215 in force; the k1fees review's M2):

| Option | Leaf spare | T1-4 funding | Receiving room | A full-balance member abandoned at G4, nets at 10 / 50 sat/vB | Host's stake against abandoning it, beyond the capacity |
|---|---|---|---|---|---|
| **(b) decided** | 799 | 407,019 | 100,000 | 97,663 / 88,263 | what the state pays above the capacity: 1,056 at G3, 0 at G4, 1,688 at G0 |
| (d) S_min + C_E in the spare | 5,899 | 427,419 | 100,000 | above its balance at 10 sat/vB | 5,899 |
| (d′) (d) plus the spare payout's child | 8,236 | 436,767 | 100,000 | above its balance at 10 sat/vB | 8,236 |
| **(e) as the member's opt-in** | 799 | 407,019 | 97,663 at a 10 sat/vB `join` rate | at least its largest balance (97,663) at 10 sat/vB, no pin; 88,263 at 50, 9,400 short | at least the reserve, 2,337, in every state; plus the state's surplus |

[X: AS "OD-16" and "D2-5 net of fees"]

**The decision (owner, 2026-12-13): (b).** What the owner decided:
- **No host reserve by default.** A K = 1 leaf keeps only S_min = P(R) + 546 (799 sat at 0.1 sat/vB), which pays the end-date payout's fee and stays above dust.
- **The member's exit cost is shown before joining.**
- **An optional member join setting requires a host reserve**, 2,337 sat at the 10 sat/vB planning rate (the k1fees figure).
- **(d) and (d′) are dropped.** #215 removed what they were for: the member no longer needs a coin to confirm the leaf transaction at E, and the kickoff payout folds the spare in, so the spare payout's separate child is gone.

**Specified here, not decided by the owner** (D-sparedoc-3 to D-sparedoc-6, D-sparedoc-10 to D-sparedoc-12; pending review; the rule is `spec/terms.md` 4.2a "The opt-in host reserve", tests 33 to 39):
- **The setting** `require_host_reserve`, off by default, for design-2 lobbies of spare rule 1 only (any other lobby does not fit while it is on).
- **Per leaf:** `host_reserve` = C_leaf at the member's `planning_feerate` when it sends `join`, fixed for that seat (below). It is 2,337 sat at 10 sat/vB at every member count, so the owner's figure holds in a 4-member and a 64-member factory alike.
- **Declared before signing:** in `join` record 10 (`spec/messages.md` 6.3). The host refuses a value above ⌊`channel_sat` / 2⌋ there, with seat state 7 and reason 20, before any seat exists; within the cap it MUST accept and route by it. The same value goes in the member's `accept_channel` record 34 (`channel_reserve_satoshis`), on which the host never aborts, because it arrives after every partial signature (`spec/channel.md` 8.1).
- **The member's check** is L2a (`spec/channel.md` 7.3), already in the channel engine with 0 meaning none.
- **Old channels** keep their saved record 34 (0). A host built before record 10 refuses it as an unknown even record, so an opted-in member never enters its lobby (fail closed).
- **Privacy:** record 10 shows the host that this member opted in (D-sparedoc-11).

**Per leaf and per factory.** For each state the host can leave the member's path in at E (k1fees L4), the member's shortfall is its bump above R less what that state pays it above the capacity. **C_leaf** is the largest over the states of its own leaf, whose transactions pay this member alone; **C_factory** is the largest over every state, a shared state counted as if this member bumped it alone (fail closed). The reserve is C_leaf. C_factory is shown at join, labelled "if you alone push the shared levels", and never reserved: a shared state pays every member under it more than its capacity, any of them can bump it, and its size grows with the members it pays (the distribution transaction is 81 + 43·n vB). In T1-4 [X]:

| The host stopped after | The member sends | It is paid | Its bump at 1 / 10 / 50 sat/vB | Short of the capacity by, at 10 / 50 | Counted in |
|---|---|---|---|---|---|
| G0 nothing | the distribution transaction (253 vB, for all four) | 101,688 | 338 / 3,614 / 18,174 | 1,926 / **16,486** | C_factory |
| G1 the root kickoff | the root output's payout (167 vB, two members) | 101,562 | 0 / 2,763 / 13,883 | 1,201 / 12,321 | C_factory |
| G2 the depth-1 kickoff | the depth-1 output's payout (124 vB, this member only) | 101,309 | 0 / 2,337 / 11,737 | 1,028 / 10,428 | both |
| G3 the leaf kickoff (D2-5) | the kickoff payout (#215, 124 vB) | 101,056 | 0 / 2,337 / 11,737 | 1,281 / 10,681 | both |
| G4 the leaf transaction | the channel payout (124 vB) | 100,000 | 0 / 2,337 / 11,737 | **2,337** / **11,737** | both |
| **C_leaf; C_factory** | | | | **2,337 / 11,737; 2,337 / 16,486** (both 0 at 1 sat/vB) | |

At other member counts [X: AS "OD-16 per leaf / per factory"; shapes [4, 3] at 23 and [4, 4, 3] at 64, beyond T1's table, for illustration]:

| Members | C_leaf at 1 / 10 / 50 sat/vB | C_factory at 1 / 10 / 50 sat/vB |
|---|---|---|
| 4 | 0 / **2,337** / 11,737 | 0 / 2,337 / 16,486 |
| 23 (the first milestone's cap) | 0 / **2,337** / 11,737 | 0 / 9,933 / 57,173 |
| 64 | 0 / **2,337** / 11,737 | 893 / 27,389 / 145,149 |

Counted as a lone bumper, the reserve would grow with the factory and pass the cap of ⌊`channel_sat` / 2⌋ at 23 members and 50 sat/vB, so no such lobby would fit. Counting each shared state by the member's share (its bump divided by the members it pays) adds nothing to C_leaf at any figure above. **The cap:** C_leaf passes ⌊`channel_sat` / 2⌋ (50,000) only above about 213 sat/vB [X]. **The rate is fixed at `join`:** the wallet computes the reserve when it joins, saves it with the seat and never recomputes it, so the value at channel open is the one declared.

A bump is 0 where the keyless anchor-only child already reaches the rate: about 1.34 sat/vB on a 124-vB step, 1.11 on 167 vB, 0.84 on the distribution transaction [X].

**What the opt-in buys.** At its `join` rate and absent a pin (11,337 for a stranger's P2A pin, 11,680 for the host's at G3, at 10 sat/vB, both shown beside the figure), the member is paid at least its largest possible balance in every state of its own leaf. In a shared state the payout's surplus pays part of the bump; a member that alone bumps a shared state may pay up to C_factory, shown at join. Above the `join` rate the shortfall is smaller by the reserve. It costs the member `host_reserve` of receiving room for that channel, and nothing else. It costs the host no capital: the reserve is room the host does not sell anyway in a K = 1 leaf.

**Why (b), in one paragraph.** With #215 every path at E is payable from the member's own payout with no wallet coin. Under (b) a member's worst loss is a fee, never principal: 0 at 1 sat/vB, 1,281 to 2,337 at 10, 10,681 to 11,737 at 50 (16,486 if it alone pushes the distribution at 50) in T1-4 [X]. The owner's row 193 says whoever has a real interest in getting the coins out pays above R, and the designer's own coverage puts "the account balance onchain, minus mining fees" [S 1242/2:273-274]. (b) costs no host capital and no receiving room; the cautious member can buy the designer's guarantee with its own room.

**The catch, stated plainly.** Under (b) the host's stake against abandoning a full-balance member is what the state pays above the capacity: 1,056 at G3, nothing at G4. At high fees a cost-minded host may let such a member pay its own way out at E (2,337 at 10 sat/vB) rather than force it out (13,686 at 10 sat/vB). The member still gets its money, less fees. The designer's "then the LSP always has something to lose at the timeout" [S 1242/1:386] holds by default only to that extent; the opt-in makes it hold, for the member's own leaf, up to the `join` rate. That is D-sparedoc-2's deviation.

## 7. Who pays, in every way a member leaves or is left

"Pays" means fees above R. R and every 240-sat anchor are prepaid by the host from the funding (`spec/exit.md` 5.1, 5.9). Figures at 1 / 10 / 50 sat/vB, T1-4, from the k1fees review's section 1, recomputed in AS where marked [X].

| Way | On chain | Who pays, from what | Member gets | Cost at 1 / 10 / 50 sat/vB |
|---|---|---|---|---|
| **Cooperative close** (`spec/close.md`) | One transaction, 296 vB: each member's balance, the host's change, P2A | The host, from its share; signed live at the market rate | **b exactly** | 296 / 2,960 / 14,800 for the factory [R] |
| **Rotation**, departing output (`01-early-leave.md` 4.4 (c2); LADDERING-DESIGN 5.3) | One output of the rotation day's transaction | The host | **b exactly** | shared with the close-and-fund |
| **Forced exit by the host** (H6, H-1; `close_request`, CH-21) | Root kickoff, depth-1 kickoff, leaf kickoff, leaf transaction, the host's commitment | The host, from its own coins, by children on the anchors | **b exactly**, on the commitment's `to_remote`, never reduced by a fee (`spec/channel.md` 4.5) | 288 / 13,686 / 68,766 to the host (path 0 / 10,626 / 53,386 [X] plus commitment 288 / 3,060 / 15,380) |
| **End date, the host did nothing**, with #215 (G0 to G4, section 6) | One payout per state, or the distribution | The member, from the payout itself, no coin needed (or anyone's coin by P2A) | its capacity plus the state's surplus, less its bump | e.g. G3: 0 / 2,337 / 11,737 from 101,056 [X] |
| **End date, without #215** (rule-1 trees until #215 is built; the B0-3 gate keeps such a factory at zero balance) | Leaf transaction (needs a **wallet coin**), then the channel payout | The member | 100,000 (+546) | 0 / 2,763 + 2,337 / 13,883 + 11,737; frozen above about 1.1 sat/vB when coinless |
| **Leaving alone before E** (U-1) | d + 2 tree steps, its own commitment, the sweep of `to_local` | The member; above about 1.1 sat/vB it needs a coin | b less fees | 137 / 15,306 / 78,186 (tree steps 0 / 10,626 / 53,386 [X]; commitment and sweep `spec/channel.md` 6.4) |
| **Assisted account closure** (designer, 1242/2:985-1065; after 1.0, OD-11) | The host's on-chain HTLC funding and the member's claim, about 385 vB; no factory transaction | The member, prepaid off-chain from its balance [S 1242/2:1031-1033] | b less fees | about 385 / 3,850 / 19,250 [R, approximate] |
| **Key handover** (designer, 1242/2:994-998) | Nothing, at once; the host later reclaims the seat cheaply | Nobody; the member has drained its balance over Lightning first | what it drained, less Lightning fees | 0. **Not in Gazpacho** (Q4, MT-04): the factory key also controls the channel output |
| **Leaf release** (b′) (`01-early-leave.md` 4.3; a spec to write) | One transaction, later, when the host publishes the levels above: the output into the leaf kickoff to the host | The host, at rate ≥ R | nothing (b = 0, K = 1 only) | 0 to the member; the host saves the seat's 101,056 payout at E |
| **A drained member that goes silent** (no handover, no release) | The kickoff payout at E | The host's loss | **101,056** at E, by design (`01-early-leave.md` EL-C6) | the host loses 101,056 unless it closes, rotates or forces (13,686 at 10 sat/vB) |

**The order of cost for a member with a balance:** the host closes or rotates (free to the member); waiting for E (its own payout's fee, no coin); the assisted closure, once built (about 3,850 at 10 sat/vB); leaving alone (15,306 at 10 sat/vB, with a coin).

## 8. Risks, and what is deferred

**Risks carried under (b):**
- **A cost-minded host lets full-balance members pay their own way at E** (section 6, "the catch"). Bounded by C_leaf for the member's own leaf and by C_factory if it alone bumps shared levels; both shown before joining; the member can opt in. Revisit if signet shows it.
- **A locked member above the anchor-only rate** is delayed, not robbed: its watcher can send only the anchor-only child, so a payout above about 1.34 sat/vB waits for an unlock (`KICKOFF-PAYOUT.md` 4 (a) "Liveness").
- **Pins.** A stranger's P2A pin on a payout costs the member at most 11,337 at 10 sat/vB; the host's pinned leaf transaction at G3 costs it 11,680 (AC6). C_leaf and C_factory use the no-pin column for the reserve; the join screen shows the worst pin as well (`spec/exit.md` 5.10).
- **The drained, silent seat** costs the host 101,056 at E until the leaf release (b′) or a close takes it (L1 of the k1fees review).
- **The host's answer deadline to `close_request`** (`close_answer_blocks`) is still undefined (`spec/exit.md` open point 39; EL-C4 proposes 36 blocks on signet).

**Deferred:**
- **Sales from the stock** (K > 1): Slices 6a and 6b of the re-slicing proposal, after OD-40 (section 10).
- **The leaf release (b′):** a spec to write before rotation (EL-C3).
- **The assisted account closure:** after 1.0 as planned (OD-11), with an outside swap service in 1.0 (EL-C7); the owner may pull it in.
- **Key handover:** not planned (Q4); the release gives the same for K = 1 without the key leaving the wallet.
- **Per-member capacities** (different c per member): not written (`spec/terms.md` open point 6).
- **The opt-in reserve once balances can exceed the capacity** (sales, 1.1): coverage I1 replaces it for K > 1.

[MILESTONE-ONLY] MT-64, The opt-in host reserve sized on one-member stall states. Here: section 6's `require_host_reserve`, sized per leaf by C_leaf over the K = 1 leaf's own states and checked against a fixed capacity. Real 1.0: in K > 1 leaves the member's protection is coverage I1 over every frontier of its path (capacity plus its share of unsold stock), with its own reserve coin above it; the opt-in reserve stays for K = 1 leaves. Designed: `docs/full-scope/02-liquidity-sales.md` 6.

## 9. What the designer says, cited

Read first-hand from the raw posts, 2026-12-13. Each line is a short quote with its post and line.

| Topic | Quote | Post:line |
|---|---|---|
| What the stock is | "an amount that the LSP has inside the factory, which it can use to add more liquidity to the channels" | 1242/1:173 |
| Why a separate output | "the only way for the LSP to provide actual inbound liquidity is to lock up funds in an `L`-only output, effectively the "sales stock" of liquidity" | 1242/1:929; 1143/1:414 |
| The business | "the LSP always sells liquidity, and, once sold, does not ever take it back" | 1242/1:447 |
| The business | "If we assume that the LSP is in the business of selling liquidity" | 1143/26:9 |
| One client | "If there is only one client, such a construction is pointless" | 1242/1:452 |
| Many clients | "we need a unidirectional scheme transferring liquidity from the LSP to more than one client" | 1242/1:453 |
| Chaining | "instead of *replacing* old state, the mechanism *chains* new state on top of old state" | 1242/1:500 |
| Its cost | "unilateral exit cost is proportional to the number of updates" | 1242/1:501 |
| The client's guard | "by simply not co-signing a spend" | 1242/1:525 |
| Spend once | "forces the LSP to only spend each of the liquidity stock UTXOs at most once" | 1143/16:121-122 |
| The burn | "its fee is effectively the entire value of the liquidity stock" | 1143/16:264-265 |
| The poison | "the 'poisoning' transaction which splits the LSP liquidity stock amongst all the clients is valid ebfore the `CSV` condition is met" (sic) | 1242/1:237 |
| The inversion | "LSP-unilateral `L` outputs are split among clients" | 1242/1:615 |
| The inversion's purpose | "a way to force the LSP to handle unilateral closes and pay for them" | 1143/26:9 |
| The host must pay | "the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes, or else it risks loss of all funds still locked in that part of the sub-tree" | 1143/26:18 |
| Clients bump their own | "they can trivially fee-bump this alternate timeout transaction to any level" | 1143/26:16 |
| The reserve on the host | "Assuming the LSP does not impose a minimum reserve, but the clients do impose a minimum reserve on the LSP, and the channels start with all funds owned by the LSP, then the LSP always has something to lose at the timeout" | 1242/1:386 |
| Coverage | "the account limit plus a share of liquidity-in-stock" | 1242/2:323 (passage 318-326) |
| Coverage, net of fees | "put the account balance onchain, minus mining fees" | 1242/2:273-274 |
| A buffer (on the coverage, and on each channel; not about the stock) | "plus some extra amount as a buffer"; "plus a little extra" | 1242/2:280-281; 1242/2:256 |
| Above coverage | "the LSP has an incentive to not pay for unilateral exit of the client" | 1242/2:330-331 |
| The client's own coin | "the client can always enforce its account balance by being able to pay for its own unilateral exit" | 1242/2:338-340 |
| Selling room | "This is really just purchasing inbound liquidity from the LSP" | 1242/2:162-163 |
| No coin, no exit in a spike | "if the client has no external UTXO at all … the client has no practical way" | 1242/1:268 |
| No coin, no exit in a spike | "during fee spikes, if the client cannot pay exogenous fees, it cannot initiate a unilateral exit" | 1242/1:701 |
| Cooperative exit | "the client may cooperately exit with the LSP" (sic); the client signs the path's outputs to the LSP | 1242/1:394-398 |
| Drained first | "the cooperative signing or private key handover can be done as a separate step after the client has drained its funds" | 1242/1:415 |
| Handover | "if the client has 0 account balance, it can trivially hand over the private key" | 1242/2:997-998 |
| Assisted closure | "The client pre-pays for the onchain fees, deducting from its account balance" | 1242/2:1031-1033 |
| Mutual exit by swap | "the LSP can offer a mutual exit where the client swaps funds inside the mechanism for onchain funds using standard HTLCs" | 1143/1:386; 1242/1:901 |

**SuperScalar's handling** (the import at `50f7fa13`, `core/superscalar/IMPORT.md`). The leaf stock is set by `factory_set_leaf_stock` and its CSV by `l_stock_csv` (default 144). The capacity mode of SuperScalar #495 (`factory_set_member_capacities`, `factory_capacity_funding_amount`) sizes the tree bottom-up from per-member capacities and the stock; its default stock is 546 (`capacity_leaf_stock`), and `leaf_output_amounts` refuses a stock below dust (`spec/terms.md` D-b03spec-1, D-b03spec-2). Spare rule 1 is that mode with every capacity c and the stock S_min(R); the member rebuilds the tree with both builders and compares them byte for byte (`spec/terms.md` 4.2a step 3). Upstream's design-2 payouts (#508) give the stock a payout only when it covers the payout's fee, its anchor and 546 sat; Gazpacho builds its own payouts (`DESIGN-2-BUILD.md` 2.4a).

## 10. Where this is implemented or planned

| Piece | Where specified | State (2026-12-13) | When (the plan in force, `docs/SLICES.md` "The spare"; slice names of the re-slicing proposal draft 5 are proposed) |
|---|---|---|---|
| Spare rule 1, the minimum spare | `spec/terms.md` 4.2a; `spec/messages.md` 7.2 record 52; `spec/safety-rule.md` C8 | Spec merged (#234); built 2026-12-17 (B0-3's rule-1 pull request; owed: `terms.md` 12 tests 26, 27, 30 to 39) | Slice 2, balance gate B0-3 (`docs/SLICE-2-PLAN.md` 0) |
| #215's kickoff payout (the M2 fix, B0-3's gate) | `spec/exit.md` 3.1, 5.10; `KICKOFF-PAYOUT.md` | Spec merged, owner OD-1 (a); built (B0-1, #247) | Slice 2, with B0-3 |
| OD-16 (b): no default reserve; the opt-in `require_host_reserve`; the exit-cost display | `spec/terms.md` 4.2a "OD-16 decided", 9; `spec/channel.md` 7.2, L2a; `spec/exit.md` 5.10 | Decided 2026-12-13; spec in this pull request (`spec/messages.md` 6.3 record 10 and reason 20 added in fix round 1). Code: L2a is already in the channel engine with 0 meaning none (its default stays 0); built 2026-12-29: the setting, C_leaf, record 10 at both sides, record 34's value and the display (D-hostres-1 to D-hostres-8, section 11); owed: `terms.md` 12 tests 34 and 35 on chain, with balances | Slice 2, with the B0-3 / rule-1 code and the channel engine's CH-14 checks (SL2-B5) |
| The host's sweep leaving a small spare | `spec/terms.md` D-b03spec-11, test 31 | Spec merged | With the host's design-2 recovery |
| The spare as liquidity stock for K > 1 sales | `docs/full-scope/02-liquidity-sales.md` 4 to 6 (C-1, C-13, C-15, C-16); `spec/sale.md` to write | Designed, not specified; blocked on OD-40 (I1 + I2 in place of #215's invariant) and OD-4 | Slice 6a (shared leaves without sales), Slice 6b (the sale round) |
| Leaf release (b′) | `docs/full-scope/01-early-leave.md` 4.3, EL-C3 | Designed; **a spec to write** (SAFE, two reviews) | Slice 4b in draft 5 (rotation carrying balances): its spec step, with 09 and F11, and its regtest set; Slice 4a builds only the `DeterministicSign` primitive it uses; refused in K > 1 leaves (6a) |
| Assisted account closure (host-run swap-out) | Designer 1242/2:985-1065; register row 113; `01-early-leave.md` EL-C7 | Not designed in Gazpacho | After 1.0 (OD-11); the owner may pull it in |
| Key handover | `spec/exit.md` 1.1; MT-04 | Not planned (Q4) | — |
| Per-member capacities | `spec/terms.md` open point 6 | Not written | Not scheduled |

## 11. Decisions, tagged

- `[OPTIONS] D-sparedoc-1 OD-16, the exit-fee provision for K = 1 leaves under spare rule 1, after #215 — designer: the LSP "***must*** initiate the unilateral exit itself, *and* pay … or else it risks loss of all funds still locked in that part of the sub-tree" (1143/26:18) and "the clients do impose a minimum reserve on the LSP" (1242/1:386); yet coverage puts "the account balance onchain, minus mining fees" (1242/2:273-274) — options: (b) no provision, the member pays its payout's fee from the payout; (d) S_min + C_E in the spare (+20,400 funding in T1-4); (d′) (d) plus the spare payout's child (+29,748); (e) a member-imposed host reserve — choice: the owner's, 2026-12-13: (b) by default, with (e) as the member's opt-in join setting (2,337 sat at 10 sat/vB), sized per leaf by C_leaf (D-sparedoc-10); (d) and (d′) dropped because #215 removed their purpose — revisit if signet shows hosts letting full-balance members pay at E instead of forcing them, if the owner wants (e) on by default, or when balances can exceed the capacity (sales).`
- `[DEVIATION] D-sparedoc-2 No host reserve by default — designer: "Assuming the LSP does not impose a minimum reserve, but the clients do impose a minimum reserve on the LSP, and the channels start with all funds owned by the LSP, then the LSP always has something to lose at the timeout" (1242/1:386); Gazpacho had proposed a reserve of at least C_E (D2B-21, CN-D18) — options: reserve on by default; off by default with an opt-in; none — choice: off by default with the opt-in (owner OD-16 (b)); the member's loss is bounded by C_leaf in its own leaf (C_factory if it alone bumps shared levels) and is a fee, never principal; the designer's coverage is itself net of mining fees — revisit as D-sparedoc-1.`
- `[OPTIONS] D-sparedoc-3 Where the opt-in reserve travels — options: (a) the member's accept_channel record 34 channel_reserve_satoshis, as channel.md 7.2 already specifies for host_reserve; (b) a new join record so the host can refuse the seat before the round; (c) a lobby term the host sets — (a): no new record number, the field already means the reserve the member imposes on the host, and the member enforces it alone (L2a); (b) would send a member condition to the host before signing, which terms.md 9 avoids; (c) would make the host choose for the member — revisit if hosts need to price the reserve before the round. **Amended in fix round 1 (revsdb M1, D-sparedoc-12): record 34 stays the channel's carrier, and the value is also declared first in join record 10 so the cap is enforced before signing.**`
- `[OPTIONS] D-sparedoc-4 The reserve's amount — options: (a) C_E of exit.md 5.10 (the kickoff payout's bump only, 2,337 at 10 sat/vB); (b) C_stall, the largest over the stall states G0 to G4 of the bump less the state's surplus above the capacity (2,337 at 10, 16,486 at 50); (c) the old pre-#215 C_E, 5,100 — (b): it equals the owner's 2,337 at the 10 sat/vB planning rate and still covers the state that is worst at other rates (G0 at 50 sat/vB, which (a) understates; k1fees L4); (c) is stale — revisit when exit.md 5.10's C_E is redefined over the stall states (k1fees L4), then the two become one. **Amended in fix round 1 (revsda M1, D-sparedoc-10): (b) counted every state as a lone bumper, which grows with the member count; the reserve is now C_leaf, the states of the member's own leaf (2,337 at 10 sat/vB at any count), and C_factory, the old (b), is shown but not reserved.**`
- `[OPTIONS] D-sparedoc-5 What the host may do with a requested reserve — options: (a) accept any value up to floor(channel_sat / 2) and route by it, abort with blame above; (b) a host term to refuse reserves; (c) refuse freely at channel open — (a): in a K = 1 leaf the reserve costs the host no capital (it is room it cannot sell), a refusal at open would fail the round for every member, and a host term would split lobbies on a member's private choice; the bound stops a member from turning a channel into a non-channel — revisit with sales, where reserved room is room the host could sell, or if hosts are seen to decline opted-in members in later lobbies (D-sparedoc-11). **Amended in fix round 1 (revsdb M1): the refusal above the bound is at join (seat state 7, reason 20), never an abort after partial signatures; the host never aborts on record 34.**`
- `[UNCLEAR] D-sparedoc-6 G0's shared bump — the distribution transaction pays all four members, and whoever bumps it first pays for all — options: count it shared (a quarter each); count it as one member's — choice: one member's (fail closed) in C_factory, which is shown at join; the reserve, C_leaf, counts no shared state (fix round 1, D-sparedoc-10) — revisit if the wallet ever coordinates bumps among members.`
- `[OPTIONS] D-sparedoc-7 Which roadmap document carries the spare work — the re-slicing proposal draft 5 is not in force; docs/SLICES.md is — options: SLICES.md with draft 5's slice names noted as proposed; ROADMAP.md (proposed itself); wait for draft 5's adoption — SLICES.md, a new section "The spare", with the slice names of draft 5 marked proposed, so nothing is lost if draft 5 changes — revisit when the owner adopts a re-slicing draft.`
- `[UNCLEAR] D-sparedoc-8 The leaf release (b′) as the drained seat's answer — designer: cooperative signing, or handover after draining (1242/1:394-398, :415); Gazpacho turned handover off (Q4) — options: specify (b′) with rotation; leave the drained seat to the close or rotation; handover — specify (b′) at Slice 4b's spec step (draft 5, with 09 and F11; fix round 1, revsda M3), K = 1 and zero balance only, because it carries the host's saving (101,056 per silent drained seat in T1-4) without the key leaving the wallet — revisit at the rotation build (Q17).`
- `[OPTIONS] D-sparedoc-9 The assisted account closure — designer: the cheapest cooperative exit for a member with a balance (1242/2:985-1065) — options: after 1.0 as planned (OD-11), with an outside swap in 1.0 (EL-C7); pull it into 1.0 — after 1.0 as planned, noting that the owner may pull it in; it needs a host-run swap-out and is a SAFE spec of its own — revisit at the owner's call on OD-11.`
- `[OPTIONS] D-sparedoc-10 Per leaf or per factory (fix round 1, revsda M1) — designer: coverage is per client, "the account limit plus a share of liquidity-in-stock" (1242/2:322-323) — options: (a) per factory, every stall state as if this member bumped it alone (2,337 / 9,933 / 27,389 at 4 / 23 / 64 members, 10 sat/vB; 57,173 at 23 members and 50 sat/vB, above the cap, so no such lobby would fit); (b) per leaf, the states only this member is paid by (2,337 at every count); (c) per leaf plus each shared state's per-member share (identical to (b) at every figure computed) — (b): it is the owner's 2,337 at every member count, it is fixed at join, and a shared state's extra is a fee in a state whose payout already pays a surplus and which any member under it can bump; (a)'s figure is shown at join as C_factory — revisit if the owner wants (a), capped, or if signet shows members bumping shared states alone.`
- `[DEVIATION] D-sparedoc-11 The opt-in is visible to the host (fix round 1, revsdb L3) — terms.md 9 sends no condition to the host, but join record 10 carries the opt-in's result before signing — options: declare in join (visible, refusable before signing); declare only at open (visible later, refusable only after partial signatures); pad every member to a common reserve — declare in join (revsdb M1); the host's duty not to treat the seat differently binds within the lobby only — revisit if hosts are seen to drop opted-in members.`
- `[OPTIONS] D-sparedoc-12 Where the cap is enforced (fix round 1, revsdb M1) — options: (a) the host aborts on accept_channel record 34 (sent after every partial signature, channel.md 8.1: every member's round Unfinished, a new outpoint); (b) join record 10, refused before any seat exists (new even record, lobby_status reason 20); (c) a record in the signed ready — (b): nothing is signed with a member whose declared value breaks the cap, and an older host refuses the even record, failing closed; record 34 stays the channel's carrier, never a reason to abort — revisit if the declaration is folded into a signed ready.`
- `[CRITICAL] D-hostres-1 L2a also counts the member's own payments on their way out — terms.md 4.2a and channel.md 7.3 counted balance plus pending incoming — options: (a) as written: a host can wait until the member pays, fill the room behind that payment, then fail it: the balance comes back above the line and the host has less than the reserve to lose; (b) count them until the host fulfils them, as L5 does, at the member, in the host's offer and in the invoice's room — (b): it can only refuse more, nothing changes without the setting, and an honest host loses nothing but a room it could not keep — revisit at the reviews; the spec's two sentences are changed here.`
- `[CRITICAL] D-hostres-2 The host no longer refuses an accept_channel whose record 34 is not the join's — the opening (B9c, B9-5) refused every value but its own — options: (a) keep refusing: safe for the host, but it comes after every partial signature and spends the round (terms.md 4.2a forbids it); (b) follow the spec: keep the value as evidence and route by the larger — (b): the member can only narrow its own room by it, and what binds the member is its own check; a smaller value gains it nothing, since the join's is still used — revisit if a host should also blame the member for it.`
- `[OPTIONS] D-hostres-3 A reserve of 0 — C_leaf is 0 where the anchor-only child reaches the planning rate (1 sat/vB) — options: (a) record 10 = 0; (b) no record 10 — (a): messages.md 6.3 says present exactly when the setting is on; it tells the host the setting is on though it costs nothing — revisit if hosts are seen to treat it differently.`
- `[OPTIONS] D-hostres-4 Which setting and rate a join uses — a lobby opened before the person changed the conditions holds its own copy — options: (a) the copy; (b) the person's conditions as saved when the join is built — (b), one way only: a reserve turned on, or a higher rate, reaches a lobby not yet joined; turned off, or its rate lowered while the copy has it on, the copy the lobby was opened with stands, as every loosening (with the setting on in both, the higher of the two rates is declared; rev450a L1, fix round 1). A seat already joined keeps its value and is never left or changed for it — revisit with the copying rule (local-api.md 13.2).`
- `[OPTIONS] D-hostres-5 Where the value is kept — options: (a) a new version of channel_terms' 32 bytes; (b) a field of its own, only when it is not 0, and the host's evidence in a record of its own — (b): a channel without a reserve keeps its bytes, and an older program stops on a journal with one instead of taking it for 0 — revisit never, unless channel_terms changes version.`
- `[OPTIONS] D-hostres-6 A lower planning rate under a required reserve — it shrinks the reserve of every join not yet sent — options: (a) a loosening, confirmed as one; (b) not — (a), under the exit cost's name, since it is the same rate — revisit with the conditions screen.`
- `[OPTIONS] D-hostres-7 A round whose member is not a seat of its lobby — options: (a) open the channel with no reserve; (b) refuse the opening ("seat") — (b): the two cannot differ in a round the lobby handed over, and a reserve is never lost to a damaged record — revisit never.`
- `[UNCLEAR] D-hostres-8 The host never says it read record 10 — a host that knows the record and ignores it is not found out before the round is signed — options: (a) an echo in lobby_status, which binds nothing; (b) none — (b): every payment above the line is refused by the member's own channel, whatever the host does, and no commitment above it is ever signed — revisit if the declaration is folded into a signed ready (D-sparedoc-12).`
- `[OPTIONS] D-fix450m-1 How the limit's tests reach the member's L2a since rule 39 (D-rev450c-1) — options: (a) a host that writes past every check of its own; (b) a test build with rule 39 off on the host's side; (c) smaller amounts — (a): it is what a hostile host does, and every amount and the line stay as they were; (c) would stop testing the line — revisit never.`
- `[DEVIATION] D-fix450m-2 A differing record 34 in a round's own opening — that opening (B9b) came from another branch, whose test had the host refuse the value and so spend the round — options: (a) leave it refused there; (b) keep and route by it, as D-hostres-2 says for every opening — (b): terms.md 4.2a forbids the abort; one function serves both openings — revisit with D-hostres-2.`
- `[UNCLEAR] D-fix450m-3 May fees spend the reserve (D-fix456-4, the owner's) — options: (a) leave it: the floor keeps P(r) only; (b) the honest host keeps the larger of P(r) and the reserve above R, the member's check as it was; (c) the member also fails its channel on a rate that spends it — (b) until the owner decides: it only refuses more, costs the member no room at R, and can fail no honest channel; (c) can fail one when updates cross (D-feefail-4). A hostile host can still pay the reserve to miners — revisit at the owner's answer, before the balance cap is raised.`
- `[OPTIONS] D-fix450m-4 The reserve in a solo tree — options: (a) refuse the setting there; (b) carry it at C_leaf; (c) carry it at C_factory — (b): a join does not know the tree's form, so (a) would refuse after every partial signature; the size is D-solospec-6, the owner's — revisit at ruling 122.`
- `[OPTIONS] D-fix450m-5 The saved reserve at a start — options: (a) trust the journal; (b) compare it with the seat's join while the round is held, and do not set the channel up on a difference; (c) take the larger — (b): as every other term of the channel is treated; (c) would hide a damaged record. A member that left over its host's fault and joined the same lobby again with another value, before the first attempt was resolved, has that attempt's channel refused at a start: it holds no balance then, and stays watched — revisit if a seat's value is saved with its round.`
- `[UNCLEAR] D-fix450m-6 The room shown and invoiced (D-rev450c-2) — options: (a) channel_sat − host_reserve, an upper bound, said in terms.md 4.2a; (b) also subtract the host's rule 39 margin — (a): nothing is lost when the host stops earlier, and invoices do not count the margin without a reserve either (D-feefail-5) — revisit with that blank.`
