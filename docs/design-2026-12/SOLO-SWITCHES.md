# The solo tree's switches: every lock between here and the first real factory

2026-12-30, job switch1 (piece P5, first half). Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. SAFE lane; not itself reviewed. **Nothing is opened here.** This is a map of code read at the join of P1 (#455), P3 (#458), P4 (#453), #449 and P8 (#457). Line numbers are that join's; the function or `RULE` name stands when a line moves. "Made true by" names the piece that owes it. **P5b** is the second half of P5, which opens the switch; **P2** is #460, the member's end-date walk in the node, merged here. Rows 33 to 45 came later and stand in the section they belong to; 37 to 45 are from the review of #459.

**2026-12-31, job switch2 (P5b, the preparation).** It opens nothing: no row of section 1, neither constant, not S-A, not S-B. It corrects this map where the review of #459 found it short, and builds what can be built with every lock shut. Section 9 is the design of row 22.

The test that says when it is done: `tests/program/solo_factory_regtest.py` (ctest `program_solo_factory_regtest`). Today it stops at row 13.

## 0. Before anything opens

| # | Where | What is wrong | What it could cost | Cured in |
|---|---|---|---|---|
| 1 | `core/node/signslot.c:865` `sg_build_in_solo`, `:909` `gz_sg_d2_held` | **rev453a M1, cured.** The tree's fee rate, fixed levels and funding amount came from the saved proposal and were compared with nothing, so the gate could credit a tree built at another rate than the frozen terms' | A member credited on a channel payout that pays less than its channel | **Done on #453** (f7dddaaa), at the place this map asked for: right after `gz_tree_params_solo` the three are compared with the terms' (`ZB_SOLO_TERMS_RATE`, `_LEVELS`, `_FUNDING`; refusal `GZ_ZBW_TERMS`). L1 and L2 with it: the key at the member's seat is its own (`ZB_SOLO_OWN_KEY`), the round's end height is the proposal's (`ZB_SOLO_END_HEIGHT`). **P5b must keep these comparisons** when row 7 gives other callers a solo branch |
| 2 | `core/node/signslot.c:810` `sg_build_in` | The same gap for the leaf pair, older than P4, left on purpose (D-fix453-2) | The same, for a leaf-pair factory with a balance | **Open**: before the first such factory; the solo switch does not need it |
| 33 | `ct_solo_tree`, `core/node/chanterms.c:259`; `core/node/recslot.c:346` (the host's plan, test builds); and the signer's `rebuild_solo`, `signer/hold.c:66` | **M1 again, found by the join.** Three more rebuilds of a solo tree start from the saved proposal and hold it to the terms only in part. **The rate:** the channel's terms compare it (`gz_ct_of_tree`, `chanterms.c:117`); the held payouts, the exit plan, the host's plan and the signer do not. **The fixed levels:** compared by none of them. **The funding amount** is not free: `gz_tree_solo_tree_check` (`core/tree/solo.c:235`) ties it to R_S(root) at the proposal's own rate, so it is wrong only together with the rate or the levels. #453 cured its own rebuild only | Nothing today: no build loads a solo tree, and the signing check refuses such a proposal before any nonce. After the switch, one missed check there and a member holds payouts and a channel of a tree below its terms, while the gate alone says no | **The node's half: done** (job switch2): `gz_ct_solo_terms` (`core/node/chanterms.c`) makes the three comparisons for `ct_solo_tree`, the gate's rebuild and the host's plan (`terms_differ`, `core/node/recslot.c`), each caller refusing by name (`test_node_solo solo-walk`, `node_hostrec`; D-switch2-4). **The signer's half is open: before rows 3 to 12**, with its own review |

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
| 13 | `EXIT_PLAN_BEFORE_FUNDING`, `core/node/signslot.c:672`, through `xs_build`, `core/node/exitslot.c:1372`; a design-2 tree ends at `EXIT_SAME_TREE` `:1390`: `exit-plan-refused-tree` (a missing final signature has a name of its own since 2026-12-31, `exit-plan-refused-unsigned`, so a host that lost one no longer passes as this refusal) | **No funding is signed without a plan to get the host's money back.** Today's stop for every design-2 factory | **The rule stays.** For a solo tree it asks #449's plan instead of the INTERIM one, and a refusal of that plan still fails the lobby with nothing signed | #449 has the plan; P5b calls it |
| 14 | `gz_rec_command`, `core/node/recslot.c:894`: the plan is reached by a test command alone, from a definition somebody else hands over (`gz_node_rec_arm`) | The same | The definition is made from the round: tree, payouts, every final signature, E and E_wd. The plan's save stands before the funding's signature in one list. Without the engine (`--test-host-recovery` not given, or no place left) the funding is refused by name | P5b |
| 15 | One plan a lobby: `already_planned`, `recslot.c:907` (D-449-8) | A second attempt is never funded over the first one's plan | A lobby whose planned attempt dies before its funding is sent can plan the next; else it blocks one of two places for good | **Done** (job switch2; D-switch2-6): the next attempt's plan takes the place of one whose funding was never signed, in one record; `node_hostrec` (`test_next_attempt`, `test_next_attempt_killed`). Not covered: a dead lobby still holds its place against *another* lobby |
| 16 | `rec_chan`, `core/node/chanpart.c:4432`: the host's channel of a member found by lobby and key, the first active one | It fails closed: a commitment that does not spend the plan's own output is never sent (`judge`, `core/exit/exit_hostrec.c:250`) | It finds the channel of the **funded** attempt when an earlier attempt's is still there. If not, the host recovers nothing from that member and at E pays it the whole channel. **The recovery's stop uses the same lookup** (`gz_chp_rec_stop`, `chanpart.c:4481`): it lands on the wrong channel too, and the funded one keeps taking payments until its own stop date. Only the host can lose by either | **Done** (job switch2): both look up by the plan's own output, transaction and number; `tests/node/hostrec_chan.h` (`node_lobby`) puts a failed attempt's channel before the funded one's |
| 17 | `REC_NOT_RELEASED`, `recslot.c:40` | A release runs no recovery | Stays (MT-86) | - |
| 18 | The date check, `core/exit/exit_tdl.c` | A false tip starts no forcing | Stays. The run's clock moves with the blocks instead | P8, built |
| 36 | `GZ_ACTION_BROADCAST_PACKAGE`, `program/executor.c:910`: a package is sent with no test line, unlike a single broadcast (`test-broadcast-raw`) | Nothing: a gap in what a run can show | A line for each package in a test build, so the run's record names every transaction sent | **Done** (job switch2): `test-broadcast-package`, the parent's bytes and the child's; `program_recovery` reads both, `program_release_build` finds no such line in a release |

## 3. The member's end date

| # | Lock or hook | Protects | Must be true before it opens | Made true by |
|---|---|---|---|---|
| 19 | `SOLO_ON`, `core/exit/exit_engine.c:2298`; its caller in the node, `xs_new`, `core/node/exitslot.c:135`, only under `GZ_CT_SOLO` (`tests/exit/check_solo_unreachable.py`) | No program starts a walk nobody wired | Opens with row 12's constant: switched on before the exit records load, told the member's balance before every event, its records loaded (`PAYOUT_HOLD_LOADED`), one forcing window for the exit, the channel and the host (D-enddatewalk-1, for the owner) | P2 built it; P5b |
| 20 | `sg_exit_round`, `core/node/signslot.c:1041`: the member's exit input, by `sg_held_tree` | No exit plan from a tree it does not understand. **It does not stop the ack**: it says `exit-no-tree` and tries again at every tip | Opens with row 8, by the same constant and the same rebuild, so the *rebuild* never gives a member its payouts and no plan. The plan can still be missing for reasons the ack does not share: row 37 | P2 built it; P5b |
| 21 | `gzp_bun_load`, `program/bunset.c:41` (MT-87) | A release's locked wallet does not claim to watch a solo factory | Stays. In a test build the locked wallet runs the walk already | #446, built |
| 34 | The walk's wallet and servers: `cfg.exit_solo` (`core/node/exitslot.c:138`), which no program sets | Nothing: without it each payout goes with its anchor-only child | The program gives the port and the servers' answers (D-enddatewalk-2). At the tree's own rate the test can run without; in a dearer market the payout waits | Not needed for P5b on regtest; before a real run |
| 35 | The member's payout wallet, `program/main.c:213` `payout_wport_get`: opened at the first payout take of a run, never at a start | An INTERIM member opens no wallet port | A member with a design-2 factory reopens it after a restart; else the wallet never sees the coin the end date paid it, though the chain has it | **Done in test builds** (job switch2): the node says at its start whether a design-2 channel of the member was opened in a round not given up (`gz_node_payout_held`, `core/node/chanpart.c`; `node_lobby`), and the program then opens the wallet. No build can reach that state through a whole round yet, so the program's own run of it is step 3 of section 10 |
| 22 | The factory's profile: `core/node/fundslot.c:329` saves none for a solo tree; `core/funding/funding.c:1512` calls profile 3 corrupt; `:703` always writes builder version 1; `GZ_FUND_BUILDER_VERSION_MAX`, `funding.h:164` | An older program does not start over a tree it does not know | At Live the member saves profile 2 and version 3, as `spec/journal.md` 9.4 says, and `gz_tree_builder_version_check` is called at the start. Today's writer says 1 for a rule-1 factory too, so wiring the check first needs an answer for those (D-solocode-17) | **Nobody yet: P5b** |
| 38 | One source ends the walk: a server that shows a false spend of the channel output (`core/exit/exit_engine.c:4217`), D-solo4b-6 | Nothing yet. **This one touches money:** the walk ends, and while the host is gone the member's payout is not sent | A second source is asked before the channel output's spend ends the walk | Not for the test: its one server is its own node. **Before a real run**, and before the load refusal lifts in a release |
| 39 | The alerts of the end date and the late source, D-solo4b-18; the fee help setting stored (2d, the rest) | The person hears of a payout that waits | The program shows them, each once | Not for a test build; **before a real run** |
| 40 | Part 2e: `GET exit/held`, the preview, `end-hold` (`spec/local-api.md` 16.3a), the setting's API, the screens | The person sees and may raise a payout's fee | The handlers answer from the walk | Not for a test build; **before a real run** |
| 41 | Part 2f's tests on a real saved factory: RS-3c, RS-3g, RS-3i, RS-4 | The walk is tried against a chain, not a stand-in | Each runs on a factory the switch made | They need the switch: **P5b, right after it opens in a test build, and before a real run** |
| 42 | The time rule of the ack and of C11: `gz_tree_may_ack` (`core/node/signslot.c:430`, `ACK_OWN_DEPTH`) and `core/tree/checks.c:1258`, `:1465`, all by `gz_exit_signing_check` (`core/tree/exit.c:68`), which counts the leaf pair's d + 3 steps | No ack too late to leave | **Stays.** A solo path is d + 1 steps (`spec/exit.md` 4.4a): the count is stricter than needed, never looser | - (its own figure later, with a rule change) |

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
| 37 | The same gate, `core/node/zbgate.c:177`: for a solo tree it asks the signing engine (the set, the signatures, Live) and never the exit engine | The same | The exit engine holds the plan **and** the payouts of this funding, or nothing sends the member's payout at E. The plan is made on another path (row 20) and can fail alone: no free place among the 16 exit plans (`xs_slot`, `core/node/exitslot.c:165`), a path too deep, another funding. The gate then says so with a reason of its own. Nothing is lost for good without it (a payout does not expire), but the member is credited on a tree it cannot leave alone | **Done** (job switch2): asked last, reason 17 (`GZ_ZBW_NO_WALK`), by `gz_xs_solo_walk_held` (`core/node/exitslot.c`); `node_solo_gate_walk` runs a full table, each refusal of the plan's path and an ended walk (D-switch2-5) |
| 27 | **S-B**, `core/node/chanpart.c:3222` (`design2 = 0`) | No payment on a factory's channel | The gate's answer decides it; owner decision 3 | P6 |
| 28 | **S-C / MT-58**, `chanpart.c:624` | The second lock of the same | Opens in the same change as S-B | P6 |
| 29 | Balance 0 at commitment 0, `signer/chan_balance.c:119`; `UNPROTECTED_MAX`, `:124` | No money before Live; at most 1 % after | Stay | - |
| 30 | `--test-pay-live` and the stand-in hold (MT-54) | Nothing: they fake rows 26 to 28 for tests | Not used by the solo test; deleted in P9 | P9 |
| 31 | A close with a balance (MT-26), `core/node/closeslot.c:579` | No cooperative close that forgets a member's money | Stays; the run does not close | later |

## 6. Shown to the person

| # | Where | Today | With the switch |
|---|---|---|---|
| 32 | `program/api_lobby.c:635` | The leaf pair's exit cost before joining | `GZ_TREE_LEAF_FORM_SOLO`, in the same change: else the screen quotes the wrong tree |
| 43 | The member's limit `max_exit_cost`: `core/tree/terms.c:696`, `core/node/view.c:164`, by `gz_exit_cost` | The leaf pair's cost is judged | **Stays** for the refusal: the solo cost has two steps fewer, so the limit refuses more, not less. The figure on the screen changes with row 32 |
| 44 | The host's consent amount: `gz_fund_set_aside_sat`, `core/funding/setaside.c:16` | The INTERIM requirement: the third use of the funding amount, beside row 3's two | **Changes with row 3**: R_S(root), or the host agrees to another amount than it pays |
| 45 | A Live factory's screen: `program/factories.c:1032` (the exit cost) and `:789` (the shape) | The leaf pair's | **Changes with row 32**, by the saved tree's own form |

## 7. The order

**A step that a release program runs is marked. It is not "unreachable", and it has a gate of its own.** Such a step goes in as a pull request of its own.

| Step | Rows | Does a release run it? | Its gate |
|---|---|---|---|
| 1 | 1; 8, 19, 20 | No | Done: #453, #460 |
| 2 | 33 | The three comparisons: no (the node's solo code is shut; #449's plan is a test build's). The signer's half: no (row 11) | A proposal at another rate, with other fixed levels, with another funding amount: refused by name at each caller; a mutant for each comparison |
| 3 | 37, 16, 15 | No: a solo tree's gate and #449's recovery only | Their tests of the review, whole nodes |
| 4 | 35, 36 | No: `GZP_TEST_BUILD` only | `tests/program/release_build.py` finds neither line in a release build |
| **5** | **22** | **YES, at every start, for every saved factory** | A start with every saved form of section 9, the exact outcome of each. **A start refused over a live INTERIM factory keeps a person from an exit** |
| **6** | **13**, with 14 | **YES: the branch goes into `sg_outcome` (`core/node/signslot.c:669`), where every release funding gets its plan before its signature** | Every INTERIM funding test unchanged, and a mutant of the new branch's condition: a wrong one funds an INTERIM factory with no plan |
| 7 | 3 to 12, 19, 20, 25, 32, 44, 45 in one change, which takes `--until-the-switch` out of `program/CMakeLists.txt` | As D-switch1-3 is answered: with (b), no | `tests/exit/check_solo_unreachable.py`; `program_solo_factory_regtest` run on that head with a node, not skipped (a run of `deep-checks.yml`, named in the pull request: no required job has a node); section 10 asserted in it |
| 8 | 41 | No | The four tests |
| 9 | 26 on a real factory, 27, 28 | P6 | P6's own |
| 10 | 34, 38, 39, 40 | Before a real run | - |

## 8. Decisions

- `D-switch1-1 [UNCLEAR] What "paid at the end date" means at zero balance while the host is there — with #449's plan the host forces commitment 0 before E and takes back everything; a member's balance is 0 — options: (a) each party gets what its channel says: the members 0, the host 3,000,000; (b) the host is kept from recovering, and the members are paid whole channels at E — choice: (a) for the first case: (b) would test that the host loses its capital, which the second case shows anyway — revisit when the owner reads this.`
- `D-switch1-2 [OPTIONS] How a test that must fail today is kept — options: (a) red in the suite; (b) not registered; (c) registered with an option under which it passes only at today's refusal, by name, and fails if the run stops anywhere else or goes further — choice: (c): the suite stays green, the refusal is pinned, and the switch cannot open without this test noticing — revisit: P5b takes the option out.`
- `D-switch1-3 [CRITICAL] The switch and the release program — core/tree and the signer are linked by both programs, and one constant opens rows 8, 11, 12, 19 and 20 at once — options: (a) raise the constant; S-A alone keeps a release out; (b) the constant stays 2 in the release's libraries and a test build has its own, as the node library has today; (c) a run-time word from the node, as S-A's accept_tree_design — recommended: (b), since a release then still refuses a solo tree in every layer and no node can ask the signer for more; its full cost is listed below — for the owner, before P5b.`
- `D-switch1-4 [OPTIONS] Channel size in the test — options: 100,000 (the vectors'); 1,000,000 (the plan's decision 2, recommended, not answered) — choice: 1,000,000, so P9 can go on from this test; every amount is worked out from the terms in one place — revisit with decision 2.`
- `D-switch1-5 [OPTIONS] CI shards for the node's mutants — the join's list puts 54 shards over the alarm (70 % of their time limit), which no branch did alone — options: (a) the count tools/mutate-node.py --plan names; (b) 87, the count #454 sets for the pieces in review; (c) fresh measured weights from a green merge-queue run, which may need fewer — choice: (a), 90: with #453's review cures and #460 the plan names more than 87; the faster split is #427's, taken unchanged — revisit when #454 and #427 are in main, and with (c).`

**What D-switch1-3's options really give and cost** (from the review of #459; for the owner, nothing here decides it).

- **(a) leaves a release able to load a solo tree.** S-A is asked when a lobby is opened, joined or listed (`core/node/lobbyslot.c:1853`, `core/lobby/member.c:522`, `core/node/discovery.c:228`), and never at a start over saved records. A release started on a folder, a restore or a copy that holds a solo factory would load it. Only `REC_NOT_RELEASED` (a host) and MT-87 (the locked wallet) would still refuse.
- **(c)** keeps an honest release out, but the signer then signs a solo round because a node asked, and row 10's "whatever the node says" is gone.
- **(b), recommended, keeps a release out in every layer, and costs:**
  1. It is not one constant. Rows 3, 4, 5, 6 and 10 are code (`core/tree/propose.c`; `core/tree/checks.c:523`, `:1006`, `:1160`, `:1284`; `signer/round.c:174`; `signer/rebuild.c:100`). Each needs the same compile-time switch, or (b) is (a).
  2. Two builds of `gazpacho_tree`, of `gazpacho_signer` and, with row 22's `GZ_FUND_BUILDER_VERSION_MAX`, of `gazpacho_funding`. Every program target links the right one, and a check proves that `gazpacho` links the shut ones.
  3. A second variant of signer code. The boundary scan, the signer's mutants and its vectors run on both, or the open one is unproven: the owner's yes for the signer.
  4. `check_solo_unreachable.py` proves the release variant unreachable by the preprocessor, not by one constant in one header.
  5. CI time: the node, tree and signer suites and their mutants for both variants, on a mutant job already at 90 shards.
  6. A release-variant test at each layer: a release program started on a solo factory's folder refuses by name and writes nothing.
  7. In exactly the money paths, the code that is tested is then not the code that ships. That is the purpose, and it must be said.

**Decisions of 2026-12-31 (switch2).**

- `D-switch2-1 [DEVIATION] The switch in test builds comes before parts SOLO-TREE.md 6 puts ahead of the flip — 6 orders "2d, the rest" (the servers' answers, the alerts), 2e (the program's screens and calls) and 2f's tests RS-3c, RS-3g, RS-3i and RS-4 before the load refusal lifts, and its section 8 the second source (D-solo4b-6) "before 2f" — options: (a) keep the order: no solo factory runs anywhere until all of it is built; (b) lift the refusal in test builds only, for the test on a private regtest chain with one server, and owe rows 34 and 38 to 41 before a real run — recommended: (b), only with D-switch1-3 (b) or (c): 2f's tests need a saved solo factory, which nothing can make before the switch; on a private chain nobody else runs the server, no person waits for an alert, and no money is real. In a release nothing is lifted, so 6's order stands there — revisit: the owner, with D-switch1-3; if that is (a), this falls and the order is kept.`
- `D-switch2-2 [CRITICAL] What a start does with a factory whose saved builder version and records disagree — journal.md 9.4 says "not loaded", for every form — options: (a) the whole start refused; (b) for a form a release holds (INTERIM, the leaf pair) the factory is kept to its exit: no credit, no payment, no new signature, its saved exit still runs, the person told; for a solo tree, and for any version above the software's, the whole start refused with nothing written; (c) load it and only say so — recommended: (b): the exit is made of transactions already signed, a wrong number beside them does not make them wrong, and refusing them keeps a person from their own money — revisit: the owner, before row 22 is built; journal.md 9.4 is changed in that pull request.`
- `D-switch2-3 [OPTIONS] A rule-1 factory saved as version 1 (D-solocode-17) — today's writer (core/funding/funding.c:703) writes 1 for every factory, where 9.4 wants 2 — options: (a) take 1 as 2 for a rule-1 factory for ever, say so in one line, never rewrite the record; (b) write a corrected record at the start; (c) refuse — recommended: (a): (c) refuses every rule-1 factory there is, and (b) breaks "one per live factory, never replaced". 1 is taken for rule 1 only, never for a solo tree — revisit: with the writer's cure, after which no new one is made.`

- `D-switch2-4 [DEVIATION] When the host's plan is held to the terms — its record holds the three figures but not the terms, which are the lobby's — options: (a) at the plan's command always, and at a start when the lobby is still held: a difference there is corruption, a lobby gone is not; (b) at every start, and no start without the lobby; (c) a new field with the terms' digest — choice: (a): the figures were compared before they were saved and cannot change after, and (b) would leave the host's coins because a lobby was cleaned away — revisit: with row 14, when the program calls the plan.`
- `D-switch2-5 [UNCLEAR] Row 37 once the walk has ended — nothing says whether a factory whose exit is over may still be credited — options: (a) no credit, by the same name; (b) credit until the funding is gone — choice: (a): the plan that would pay the member is spent, and a missing credit costs nothing — revisit: with S-B. The new reason is 17, the last in the gate's order, so no answer given before changes its name.`
- `D-switch2-6 [OPTIONS] A lobby's next attempt after one that died before its funding was sent (row 15; closes D-449-8 for this case) — options: (a) drop the plan when the attempt fails: a kill between the drop and the next plan leaves none, and a drop that is wrong leaves a funded factory without one; (b) a plan for each funding, two at once: twice the places, and every message, notice and loss then needs the attempt's name; (c) the next plan takes the place of the earlier one in ONE record, field 34 naming the plan it replaces — choice: (c), and only when the funding engine shows that no funding of the lobby was ever signed or sent: its one entry stands before its outcome, is this attempt's own funding and is unsigned, and every end of the lobby is Failed. Never after a restore, never when the earlier funding was seen on chain, or a member was told or a recovery begun. Everything not shown is refused, `already_planned`, as before: also a list of ends that is full (64), and a lobby whose funding waited for a person and was then declined — revisit: with row 14; a dead lobby's place for another lobby is a later record.`

## 9. The builder version at a start: the design of row 22

**Not built.** Release code: a pull request of its own, before the switch.

**The writer.** At Live the member saves in `tree_profile` the profile (1 INTERIM; 2 design 2, a solo tree included) and the version the saved proposal gives (`gz_tree_proposal_rule`: INTERIM 1, rule 0 1, rule 1 2, solo 3), not the constant 1. `core/node/fundslot.c:329` keeps `GZ_PROFILE_SOLO` as 2. A solo factory with no profile derived does not become Live. Saved bytes of an INTERIM factory do not change.

**The reader.** The funding engine keeps profile and version by funding outpoint while it loads and judges only what it can alone (field sizes, the pin, profile 1 or 2, version not 0). After every record is loaded and before the first tip, the node compares each with its proposal. Before the comparison it writes nothing, connects nowhere and signs nothing. `load_profile` stops calling a version above its own damage (`GZ_ERR_CORRUPT`); it is "newer".

**Every saved form, and its exact outcome** (member; "loads" means as today, nothing written; "kept to its exit" and "start refused" as D-switch2-2 (b)):

| # | The saved proposal says | `tree_profile` | Outcome |
|---|---|---|---|
| a | INTERIM | none: Live before the record existed, or no profile derived at the ack | **Loads.** The version is the records', 1. Nothing is written later |
| b | INTERIM | profile 1, version 1 | Loads |
| c | INTERIM | profile 1, version 2 or 3; or profile 2 | Kept to its exit, `builder-version-mismatch` |
| d | Design 2, rule 0 (record 52 absent or 0) | none, or profile 2 with version 1 | Loads |
| e | Design 2, rule 1 | profile 2, **version 1** (every one saved so far) | **Loads as version 2**, one line `builder-version-old-writer` (D-switch2-3) |
| f | Design 2, rule 1 | none, or profile 2 with version 2 | Loads |
| g | Design 2, rule 0 or 1 | profile 1; rule 0 with version 2 or 3; rule 1 with version 3 | Kept to its exit, `builder-version-mismatch` |
| h | Solo (record 54 = 1), in software whose maximum is 2 | any, or none | Start refused, `builder-version-newer`: "this factory needs newer software". Nothing written. `SOLO_NOT_LOADED` says no as well |
| i | Solo, with the switch | profile 2, version 3 | Loads, and the walk runs |
| j | Solo, with the switch | version 1 or 2; or profile 1 | Start refused, `builder-version-mismatch`. Nothing written |
| k | Solo, with the switch, Live | none | Start refused, `builder-version-mismatch`: the record is in the batch that makes it Live |
| l | Solo, with the switch, not yet Live | none | Loads: the record is not due yet |
| m | Any | version above the software's maximum | Start refused, `builder-version-newer`. Nothing written |
| n | Any, the factory ended or its funding dead | any that can be read | Not compared: nothing of it can be acted on |
| o | No proposal saved for a record's funding | any | Kept to its exit if an exit plan is saved, `builder-version-no-records`; else passed over: there is nothing to load |

A host saves no `tree_profile` (one in a host's journal stays damage). Its version is its records' alone: above the maximum is row m, else it loads.

**Its tests.** One start per row, on the journal bytes each writer really wrote (a and e from a journal of today's main, kept as a file), each asserting the name, that no record was appended for the refusals, and for c, e and g that the exit sends the same transactions as before. A mutant for each comparison. A restore (`journal.md` 9.4, Backups) runs the same function.

## 10. What the outcome test must assert once a solo factory can end

**The host gone: the figures, derived again** (`spec/exit.md` 3.1a, 5.2). The funding is 3,001,273. From E the distribution spends it whole: 21 of fee (0.1 sat/vB over its own size with three members), one anchor of 240, the rest shared by three, the remainder to the first member: 1,000,338 + 1,000,337 + 1,000,337. The program sets no wallet port for the walk (row 34), so the distribution goes with its **anchor-only child** (5.2), which "pays its whole input, 240 sat, as fee". So the chain ends with **no anchor left (0), and 21 + 240 = 261 of fees**, not 240 and 21. The members' three amounts do not change. When row 34 is cured the child may be a wallet's, and the figures are derived again, from 5.3. The host there: 5 anchors stay only while nothing spends them; the host's recovery sends each of its steps by its own rule (`core/exit/exit_hostrec.c`), and P5b derives that figure the same way before the run, not from it.

**Each member's own wallet, after E** (the switch's pull request; today nothing can end, so nothing is asserted yet). The chain's amounts are to scripts the program itself names. That the *member* was paid needs, for each member, with the host gone:

1. Before the round, its wallet's own receive address, from its wallet's API, and the script of that address, worked out by the test and not read from the journal. It equals the member's script in the proposal's record 64 and the distribution's output for its seat.
2. Before E, its wallet's total: known coins, no payout.
3. After E and enough blocks to bury it, **after a restart of the program between the round and E** (row 35), which must say `member-payout-wallet opened` with no `payout-index-take` in that run, its wallet's total through the API (`wallet-coins`) has grown by exactly its share: 1,000,338 for the first member, 1,000,337 for the others.
4. The coin is spendable: the wallet sends it to an address of the test's node, and the node confirms it.

With the host there, each member's balance is 0 and its wallet's total does not change. How each member's walk ended is asserted by name in both cases.
