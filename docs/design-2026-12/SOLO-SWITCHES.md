# The solo tree's switches: every lock between here and the first real factory

2026-12-30, job switch1 (piece P5, first half). Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. SAFE lane; not itself reviewed. **Nothing is opened here.** This is a map of code read at the join of P1 (#455), P3 (#458), P4 (#453), #449 and P8 (#457). Line numbers are that join's; the function or `RULE` name stands when a line moves. "Made true by" names the piece that owes it. **P5b** is the second half of P5, which opens the switch; **P2** is #460, the member's end-date walk in the node, merged here. Rows 33 to 36 came later and stand in the section they belong to.

The test that says when it is done: `tests/program/solo_factory_regtest.py` (ctest `program_solo_factory_regtest`). Today it stops at row 13.

## 0. Before anything opens

| # | Where | What is wrong | What it could cost | Cured in |
|---|---|---|---|---|
| 1 | `core/node/signslot.c:865` `sg_build_in_solo`, `:909` `gz_sg_d2_held` | **rev453a M1, cured.** The tree's fee rate, fixed levels and funding amount came from the saved proposal and were compared with nothing, so the gate could credit a tree built at another rate than the frozen terms' | A member credited on a channel payout that pays less than its channel | **Done on #453** (f7dddaaa), at the place this map asked for: right after `gz_tree_params_solo` the three are compared with the terms' (`ZB_SOLO_TERMS_RATE`, `_LEVELS`, `_FUNDING`; refusal `GZ_ZBW_TERMS`). L1 and L2 with it: the key at the member's seat is its own (`ZB_SOLO_OWN_KEY`), the round's end height is the proposal's (`ZB_SOLO_END_HEIGHT`). **P5b must keep these comparisons** when row 7 gives other callers a solo branch |
| 2 | `core/node/signslot.c:810` `sg_build_in` | The same gap for the leaf pair, older than P4, left on purpose (D-fix453-2) | The same, for a leaf-pair factory with a balance | **Open**: before the first such factory; the solo switch does not need it |
| 33 | `ct_solo_tree`, `core/node/chanterms.c:259`, and the signer's `rebuild_solo`, `signer/hold.c:66` | **M1 again, found by the join.** Two more rebuilds of a solo tree take the fee rate, the fixed levels and the funding amount from the saved proposal and compare none of them with the terms. #453 cured its own rebuild only. The first gives the channel's terms (P1) and, since #460, the held payouts and the exit plan; the second binds the signer's channel | Nothing today: no build loads a solo tree, and the signing check refuses such a proposal before any nonce. After the switch, one missed check there and a member holds payouts and a channel of a tree below its terms, while the gate alone says no | **Open: before rows 3 to 12.** The same three comparisons in `ct_solo_tree` (P1's or P2's branch), best as one function with row 1's; the same in the signer, whose code needs its own review |

## 1. The switch proper: proposing, accepting, signing, loading

Rows 3 to 11 open in **one change** (SOLO-TREE.md 6). Any one alone fails closed.

| # | Lock, `file:line` | Protects | Must be true before it opens | Made true by |
|---|---|---|---|---|
| 3 | The host builds the leaf pair: `core/tree/propose.c:48`, `:67` (record 52); its funding amount at `core/node/signslot.c:1498` `R1_HOST_FUNDING` | A host never proposes a tree no member can leave | Every row of sections 1 to 3. The amount becomes R_S(root) (`gz_tree_params_solo`) in both places together | P5b |
| 4 | `SOLO_NOT_YET`, `core/tree/checks.c:1160` | A member signs no tree its wallet cannot take to the end | The walk at E runs in the node and in a locked wallet; then record 54 = 1 is **required** and record 52 refused for a new design-2 proposal | P2; P5b |
| 5 | Two constants after it: `checks.c:1006` (cross-check) and `:1284` (rebuild) say `LEAF_FORM_PAIR` | Nothing alone: with row 4 open and these left, every solo proposal is refused | They follow record 54. The cross-check must run on the solo form, not be passed over | P5b |
| 6 | `SOLO_NOT_LOADED`, `checks.c:523` (`gz_tree_proposal_rule`) | No start loads a factory whose exit this build cannot run | Exit records of a solo plan load after a restart (row 15) | P2; P5b, last |
| 7 | `sg_build_in`, `sg_tree`, `core/node/signslot.c:810`, `:843`: rebuild by the leaf pair's rule only | The same refusal, for the node's six users of the rebuild: held payouts, reservation, exit input, replay, the host's begin, terms | A solo branch in the one shared function, with row 1's comparisons, not one per caller | P5b |
| 8 | `sg_held`, `core/node/signslot.c:523`, through `sg_held_tree` `:501` and `gz_ct_solo_held`, `core/node/chanterms.c:296` (`XS_SOLO_SWITCH`) | No ack without the payouts of the member's own path held | Opens with row 12's constant: a solo tree's payouts are made and saved with no leaf beside them. `SOLO_NEEDS_WALK` (`core/node/exitslot.c:370`) refuses the ack where the walk has no memory. Row 33 first | P2 built it (#460); P5b |
| 9 | `sg_reserve`, `signslot.c:564`, `D2_RESERVE_LEAF` `:599`: names the channel by the leaf's txid | No partial signature before this member's own channel is reserved | The reservation named by `gz_ct_leaf_id` (output and transaction). Two members of one transaction would else reserve one id (D-solochan-5) | P1 built the id; P5b calls it |
| 10 | `shape_of`, `signer/round.c:174`, asked at `:475`; and the round's rebuild, `signer/rebuild.c:100` | The signer signs no shape it has no checks for, whatever the node says | The signer's round rebuilds the solo tree itself (`rebuild_solo`, `signer/hold.c:67`, has the contract for it) and runs core/tree's solo rules. **Signer code: the owner's yes if the allow list or symbol list would grow** | P5b |
| 11 | `GZ_SG_SOLO_HOLD`, `signer/hold.c:56`, used at `:280` | The signer binds no channel to a solo tree | Opens by itself when `GZ_TREE_BUILDER_VERSION_MAX` (`core/tree/include/gazpacho/tree.h:578`) becomes 3 | Built (solo-3); P5b |
| 12 | `GZ_CT_SOLO`, `core/node/chanterms.h:24`, `CT_SOLO_SWITCH` `core/node/chanterms.c:333` (`solo_not_loaded`) | The node gives a solo channel no terms, so none opens or resumes | The same constant as row 11. P1's paths (outpoint, watches, penalties) run in a program | P1; P5b |

**Rows 4, 6, 8, 10 to 12, 19 and 20 sit in code the release program links too.** `gazpacho_tree` and `gazpacho_signer` are one library each, for both programs, and `GZ_TREE_BUILDER_VERSION_MAX` is one constant. Raising it, or lifting a refusal in those libraries, opens these rows in a release build as well, where only S-A (section 4) would then stand. The plan says "test builds only". See D-switch1-3.

## 2. Funding and the host

| # | Lock or hook | Protects | Must be true before it opens | Made true by |
|---|---|---|---|---|
| 13 | `EXIT_PLAN_BEFORE_FUNDING`, `core/node/signslot.c:672`, through `xs_build`, `core/node/exitslot.c:1372`; a design-2 tree ends at `EXIT_SAME_TREE` `:1390`: `exit-plan-refused-tree` | **No funding is signed without a plan to get the host's money back.** Today's stop for every design-2 factory | **The rule stays.** For a solo tree it asks #449's plan instead of the INTERIM one, and a refusal of that plan still fails the lobby with nothing signed | #449 has the plan; P5b calls it |
| 14 | `gz_rec_command`, `core/node/recslot.c:894`: the plan is reached by a test command alone, from a definition somebody else hands over (`gz_node_rec_arm`) | The same | The definition is made from the round: tree, payouts, every final signature, E and E_wd. The plan's save stands before the funding's signature in one list. Without the engine (`--test-host-recovery` not given, or no place left) the funding is refused by name | P5b |
| 15 | One plan a lobby: `already_planned`, `recslot.c:907` (D-449-8) | A second attempt is never funded over the first one's plan | A lobby whose planned attempt dies before its funding is sent can plan the next; else it blocks one of two places for good | **Open: D-449-8 (b), P5b** |
| 16 | `rec_chan`, `core/node/chanpart.c:4432`: the host's channel of a member found by lobby and key, the first active one | It fails closed: a commitment that does not spend the plan's own output is never sent (`judge`, `core/exit/exit_hostrec.c:250`) | It finds the channel of the **funded** attempt when an earlier attempt's is still there. If not, the host recovers nothing from that member and at E pays it the whole channel | P5b: look up by the plan's outpoint; run it with one failed attempt before the funded one |
| 17 | `REC_NOT_RELEASED`, `recslot.c:40` | A release runs no recovery | Stays (MT-86) | - |
| 18 | The date check, `core/exit/exit_tdl.c` | A false tip starts no forcing | Stays. The run's clock moves with the blocks instead | P8, built |
| 36 | `GZ_ACTION_BROADCAST_PACKAGE`, `program/executor.c:910`: a package is sent with no test line, unlike a single broadcast (`test-broadcast-raw`) | Nothing: a gap in what a run can show | A line for each package in a test build, so the run's record names every transaction sent | **P5b** (found by #461) |

## 3. The member's end date

| # | Lock or hook | Protects | Must be true before it opens | Made true by |
|---|---|---|---|---|
| 19 | `SOLO_ON`, `core/exit/exit_engine.c:2298`; its caller in the node, `xs_new`, `core/node/exitslot.c:135`, only under `GZ_CT_SOLO` (`tests/exit/check_solo_unreachable.py`) | No program starts a walk nobody wired | Opens with row 12's constant: switched on before the exit records load, told the member's balance before every event, its records loaded (`PAYOUT_HOLD_LOADED`), one forcing window for the exit, the channel and the host (D-enddatewalk-1, for the owner) | P2 built it; P5b |
| 20 | `sg_exit_round`, `core/node/signslot.c:1041`: the member's exit input, by `sg_held_tree` | No exit plan from a tree it does not understand. **It does not stop the ack**: it says `exit-no-tree` and tries again at every tip | Opens with row 8, by the same constant and the same rebuild, so a member is never Live with its payouts held and no plan | P2 built it; P5b |
| 21 | `gzp_bun_load`, `program/bunset.c:41` (MT-87) | A release's locked wallet does not claim to watch a solo factory | Stays. In a test build the locked wallet runs the walk already | #446, built |
| 34 | The walk's wallet and servers: `cfg.exit_solo` (`core/node/exitslot.c:138`), which no program sets | Nothing: without it each payout goes with its anchor-only child | The program gives the port and the servers' answers (D-enddatewalk-2). At the tree's own rate the test can run without; in a dearer market the payout waits | Not needed for P5b on regtest; before a real run |
| 35 | The member's payout wallet, `program/main.c:213` `payout_wport_get`: opened at the first payout take of a run, never at a start | An INTERIM member opens no wallet port | A member with a design-2 factory reopens it after a restart; else the wallet never sees the coin the end date paid it, though the chain has it | **P5b** (found by #461) |
| 22 | The factory's profile: `core/node/fundslot.c:329` saves none for a solo tree; `core/funding/funding.c:1512` calls profile 3 corrupt; `:703` always writes builder version 1; `GZ_FUND_BUILDER_VERSION_MAX`, `funding.h:164` | An older program does not start over a tree it does not know | At Live the member saves profile 2 and version 3, as `spec/journal.md` 9.4 says, and `gz_tree_builder_version_check` is called at the start. Today's writer says 1 for a rule-1 factory too, so wiring the check first needs an answer for those (D-solocode-17) | **Nobody yet: P5b** |

## 4. Release programs: stay shut

| # | Lock | Protects | Lift? |
|---|---|---|---|
| 23 | **S-A**: `core/node/lobbyslot.c:1853` `S_A_HOST`, `:368`; `core/lobby/member.c:522` `S_A`; `core/node/discovery.c:228` | No release opens, joins or lists a design-2 lobby | **No.** After P5b it is the only thing between a release and a solo tree, unless D-switch1-3 (b) is taken |
| 24 | Record 56, `core/tree/checks.c:536`, `:1160` (MT-79) | No shared slots | **No.** Row 4's change must keep this half of the condition |
| 25 | `check_solo_unreachable.py`, `check_hostrec_unreachable.py`, `tests/exit/` | The above, by reading the code | Changed with the switch to name the test-only callers, never removed |

## 5. Balance: shut in P5, opened in P6

| # | Lock | Protects | Must be true before it opens | Made true by |
|---|---|---|---|---|
| 26 | The zero-balance gate, `core/node/zbgate.c:143`, `gz_c_zb_credit_why` | A member is credited only on a tree it can leave alone | **Never lifted.** Row 1; asked once on a real saved factory after a restart (D-sologate-4) | P4 built it; #453's fix round; P5b's run |
| 27 | **S-B**, `core/node/chanpart.c` `pay_chan` (`design2 = 0`) | No payment on a factory's channel | The gate's answer decides it; owner decision 3 | **P6, built: test builds only.** `pay_opens` asks the zero-balance gate on the saved factory (`PAY_BY_GATE`), for a solo tree only; a release build keeps the line as it is (`program_release_payments`) |
| 28 | **S-C / MT-58**, `chanpart.c` `config` | The second lock of the same | Opens in the same change as S-B | **P6, built: test builds only**, by the same answer and with it (`PAY_STOP_DATE`) |
| 29 | Balance 0 at commitment 0, `signer/chan_balance.c:119`; `UNPROTECTED_MAX`, `:124` | No money before Live; at most 1 % after | Stay | - |
| 30 | `--test-pay-live` and the stand-in hold (MT-54) | Nothing: they fake rows 26 to 28 for tests | Not used by the solo test; deleted in P9. Since P6's fix round the flag speaks of a stand-in channel alone: a side that has it opens no payment on a factory's channel (`stand_in_live`, `PAY_NOT_WITH_LIVE`; D-fix462-2). A run also uses no test command that opens a channel, since that is what lifts the test signer's cap | P9 |
| 31 | A close with a balance (MT-26), `core/node/closeslot.c:579` | No cooperative close that forgets a member's money | Stays; the run does not close | later |
| 46 | The gate reads a factory from its signing round in memory, and a node holds eight (`GZ_SIGN_MAX_ROUNDS`): a ninth took the oldest settled one's place, so a Live factory's gate said no and its member froze | A credit on a factory this side cannot read | A round whose factory holds a channel of this node is never given away (`keep`, `core/signing/signing.c` `KEEP_ROUND`; `gz_chp_keeps_round`, test builds). At most four of the eight places are held so (`GZ_NODE_MAX_CHANNELS`), and each needs a channel in a factory this side signed | **Built in P6's fix round** (D-fix462-1, [CRITICAL]); nine rounds then a payment, `tests/node/chan_pay_on.h` `po_nine`. **Left:** the place is held until the channel's reservation is retired as Dead, not until the factory ends; and no test starts a node whose journal holds the nine (P9's real round) |
| 47 | The host's watch of each solo channel's output, `core/node/chanpart.c` `host_watches`, `host_spent` | The host: a member whose commitment is on chain and that pays the same balance again through the host | Built, test builds only: a spent output stops the channel for good; nothing is taken from that member while the watch is unanswered, after a start or when the view puts it off. **It does not close the loss.** A payment the host forwarded before its view spoke is lost, and so is one made before a **revoked** commitment is published, which no host code answers (`spec/journal.md`, D-jstep1-11): up to the cap for each closed channel. So the host of a run is run by the tester | the revoked half: P9 or later |

## 6. Shown to the person

| # | Where | Today | With the switch |
|---|---|---|---|
| 32 | `program/api_lobby.c:635` | The leaf pair's exit cost before joining | `GZ_TREE_LEAF_FORM_SOLO`, in the same change: else the screen quotes the wrong tree |

## 7. The order

1. Row 1: done on #453; rows 8, 19 and 20: built by #460. 2. **Row 33.** 3. Rows 22, 35 and 36. 4. Rows 13 to 16, called for a solo tree only, still unreachable. 5. Rows 3 to 12, 19, 20, 25 and 32 in one change, which also takes `--until-the-switch` out of `program/CMakeLists.txt`.

## 8. Decisions

- `D-switch1-1 [UNCLEAR] What "paid at the end date" means at zero balance while the host is there — with #449's plan the host forces commitment 0 before E and takes back everything; a member's balance is 0 — options: (a) each party gets what its channel says: the members 0, the host 3,000,000; (b) the host is kept from recovering, and the members are paid whole channels at E — choice: (a) for the first case: (b) would test that the host loses its capital, which the second case shows anyway — revisit when the owner reads this.`
- `D-switch1-2 [OPTIONS] How a test that must fail today is kept — options: (a) red in the suite; (b) not registered; (c) registered with an option under which it passes only at today's refusal, by name, and fails if the run stops anywhere else or goes further — choice: (c): the suite stays green, the refusal is pinned, and the switch cannot open without this test noticing — revisit: P5b takes the option out.`
- `D-switch1-3 [CRITICAL] The switch and the release program — core/tree and the signer are linked by both programs, and one constant opens rows 8, 11, 12, 19 and 20 at once — options: (a) raise the constant; S-A alone keeps a release out; (b) the constant stays 2 in the release's libraries and a test build has its own, as the node library has today; (c) a run-time word from the node, as S-A's accept_tree_design — recommended: (b), since a release then still refuses a solo tree in every layer and no node can ask the signer for more; it costs a second build of two libraries — for the owner, before P5b.`
- `D-switch1-4 [OPTIONS] Channel size in the test — options: 100,000 (the vectors'); 1,000,000 (the plan's decision 2, recommended, not answered) — choice: 1,000,000, so P9 can go on from this test; every amount is worked out from the terms in one place — revisit with decision 2.`
- `D-switch1-5 [OPTIONS] CI shards for the node's mutants — the join's list puts 54 shards over the alarm (70 % of their time limit), which no branch did alone — options: (a) the count tools/mutate-node.py --plan names; (b) 87, the count #454 sets for the pieces in review; (c) fresh measured weights from a green merge-queue run, which may need fewer — choice: (a), 90: with #453's review cures and #460 the plan names more than 87; the faster split is #427's, taken unchanged — revisit when #454 and #427 are in main, and with (c).`
