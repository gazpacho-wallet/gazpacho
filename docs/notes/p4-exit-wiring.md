# P4, core half: the exit engine in the composite node

Slice 1.5 plan item P4 (`docs/SLICE-1.5-PLAN.md`), the part that lives in `core/node` on `main`. The program half (the HTTP calls of `local-api.md` 16.3, the interface's leave-alone screen, the regtest S2/S3 test) waits for `integration-slice1` to take main. **Draft, not reviewed.** Written against #130's head `c33b5f6`.

## 1. What the composite gains

| Piece | Where | What |
|---|---|---|
| `ENG_EXIT` | `internal.h` engine list | One node-wide engine (5), after `ENG_SIGN` (3) and main's `ENG_FUNDING` (4); `ENG_SLOT0` moves to 6 and `ENG_N` from 13 to 14, within the 16-bit masks. Engine numbers are not saved (a timer id carries the area), so the move changes no journal |
| Exit table | `exitslot.c` (new) | Up to `GZ_NODE_MAX_EXITS` (4, decided) concurrent factory exits, each a `gz_xe_t` keyed by scope, in the caller's exit memory (decided: section 2) |
| Areas | `handoff.c`, `gz_c_area` | The engine owns area 0x0007 (Exit) and reads and writes 0x0008 (Watch, `spend_seen`): the composite routes both to it at load. Its timers and commands use 0x0007 |
| Broadcasts | `handoff.c` | `BROADCAST` and `BROADCAST_PACKAGE` allowed from areas Funding and Exit; any other engine is still a bug |
| Watch budget | `node.h`, static assertion | `GZ_NODE_EXIT_WATCHES`: per member exit 2·(D + 2) (each step's input and anchor) plus the txid watches a failed watch adds (D + 2): 3·(D + 2) = 30 at D = 8, the deepest a 256-member tree reaches. 4 exits: 120. `GZ_NODE_MAX_WATCHES` grows by it: 232 against the old 112, 248 against main's 128 (the funding engine's 64) |
| Commands | `route.c`, command 0x07xx | `GZ_CMD_LEAVE_ALONE_PREVIEW` (0x0701) and `GZ_CMD_LEAVE_ALONE` (0x0702), `local-api.md` 16.3; their results 200, 404 `no_such_factory`, 409 `already_exiting`, `host_factory`, `not_tree_half`, 410 `preview_expired`, 422 `confirm_mismatch`, 503 `chain_in_doubt` |
| View | `exitslot.c`, `view.c`, `view.h` kind 4 | `exit_progress` (`local-api.md` 16.3) as the factory object's exit fields (`GZ_VFA_*`): ready, exiting or ended; the start tip; each step's kind, state (`gz_xe_step_state`) and txid; the fewest blocks left; the fee so far (0); `ended_how`; `at_risk`. Emitted after the exit engine's saves in its bracket (node.h rule 8) and at every start (rule 7). Its id is the lobby's local id, or `fac_` and 16 hex digits for the run when none is kept (the factory's lasting id comes with the funding engine) |
| Hand-off | `exitslot.c`, `signslot.c` | `gz_c_exit_live_scope(c, scope, out)` (section 4), then `gz_c_exit_live`: when a member's factory goes Live, the plan is made and saved (`gz_xe_set_plan`), in the bracket that makes it Live (journal.md 9.1). The funding engine's `GZ_FUND_R_LIVE` report calls it on integration; on main a test hook does |

## 2. Memory

`gz_xe_t` is about 0.6 MB (a plan of up to 800 nodes for the host, 34 steps). The composite is caller-allocated (`gz_node_size()`), and four exits inside it would make it about 2.5 MB larger. **Decided (2026-12-02):** the exit table is not in `gz_node_t`. The program hands the node a caller-allocated array of `gz_xe_t` in `gz_node_config_t` (`exits`, `n_exits`), as it already hands ports. A test can give fewer. With none given, leave-alone answers 503 `exit_unavailable`. The node reaches entry i at `xs_mem + i * xs_stride`, the stride a field set at init, never a constant: `gz_xe_t` is 708,560 bytes, under 1 MB, so some multiple of it lies in 0x900000..0xa00000, and gcc folded one (minus 14 entries) into an immediate the isolation check refuses as the vsyscall page (#136's node_isolation failure). **Owner to confirm**; the alternative, a member-only `gz_xe_t` sized for 34 nodes (about 30 KB each), needs a second plan type.

## 3. The M5 gate from real state

`gz_xe_plan_member` refuses `not_tree_half` when `has_channel` or `balance_sat` is set. In Slice 1.5 no channel engine exists, so the composite fills both from the only state that could hold them: `has_channel` is 1 if any record of the channel area (0x0005, reserved) names the scope, and `balance_sat` is the sum of the member's channel balances from those records. Today both are always 0, but they come from a query, not from a constant, so the gate starts to bite as soon as Slice 2 writes channel records. A test writes a stand-in channel record and expects `not_tree_half`.

## 4. The signing inputs

The member's held tree and its final signatures are the signing engine's (`round_proposal`, `round_signed`, area 0x0002). At Live, `gz_sg_exit_input` (`signslot.c`) takes the member's round of the scope from the engine's memory, Complete or Live, with every item's final signature; decodes its proposal; and rebuilds the tree from it and the open lobby's terms with `sg_tree`, the same rebuild C1 signed. The member's place is the round's (`me`), its key the proposal's participant at that place. The verifier is the node's own BIP 340 check of each signed tree transaction (`gz_sign_tx_verify` with the node's secp256k1 context). Any of these missing gives no plan and a log line `exit-no-tree`. The plan is saved, so a start needs no rebuild.

Review points. The lobby must still be open at Live, since its terms give the tree's levels; if integration ends the slot before LIVE is reported, the terms must be kept with the factory. The exit constants are signet's (`gz_exit_signet`), the only set defined. Tests inject the round and the slot as the engine and the lobby leave them; the success path uses a stand-in verifier (the tree's signatures are fixed bytes), and a second case shows the node's own verifier refusing them.

## 5. Tests first (`tests/node/test_node_exit.c`)

1. The engine list: `ENG_EXIT` exists, its area is 0x0007, it loads 0x0007 and 0x0008 records and no others.
2. A BROADCAST_PACKAGE from the exit engine passes; from a test engine it is still a bug.
3. The watch budget: a member exit at the deepest T1 path fits; one more watch than the budget is a bug.
4. Live hand-off: the plan is saved in the same bracket as Live; a restart loads it.
5. Leave alone: preview, then confirm; a second confirm answers 409 `already_exiting`; a host factory answers 409 `host_factory`; a stale preview answers 410; with a stand-in channel record, 409 `not_tree_half`.
6. Progress view: after each step's save, the view shows the step's state.
7. The engine end to end in the composite, over a pretend chain, as `tests/exit/test_exit_engine.c` does for the engine alone: S2 at depth 2.
8. Restart in the middle of a path: the sent step is rebroadcast first.

## 6. Open points

- **Memory** (section 2).
- **`GZ_NODE_MAX_EXITS`:** 4 proposed. A member rarely leaves more than one factory at once.
- **The host's side (P5) needs its own watch design** (decided 2026-12-02; done in P5: section 7). The P4 budget, `GZ_NODE_EXIT_WATCHES`, covers **member exits only**. A host's tree-wide watches (up to 2,400) fit no static budget; even watching only the frontier, as the engine already does, is too much for a 256-member tree at once. Recorded in CONCERNS.
- **`exit_step_late`:** today a log notice. Should it also be an attention item in the view (`local-api.md` 10.2)?

## 6. As built after the reviews of #135

- **Plans and exits.** The exit memory holds up to `GZ_NODE_EXIT_PLANS` (16) plans, one per member factory gone Live, as many as the caller's memory holds (it must be aligned for `gz_xe_t`). At most `GZ_NODE_MAX_EXITS` (4) are started at once (409 `too_many_exits`): the watch budget is theirs. An ended exit keeps its place, its object and its 409 until a new plan needs the place.
- **The hand-off.** `gz_c_exit_live_scope` takes the member's Complete or Live round, requires the finals of its own path only, takes its place and key from its seat, and refuses a path deeper than the budget. A failure is logged once (`exit-no-tree ... why=N`, `exit-no-plan`, `exit-table-full`) and tried again, one hand-off a tip. The saved plan is logged (`exit-plan`, `exit-plan-step` lines).
- **Budgets.** The exit engines' worst step, `XS_MAX_STEP_ACTIONS` and `XS_MAX_STEP_BYTES` (internal.h), counts in the composite's list (`GZ_NODE_LIST_ACTIONS` 1152).
- **Records.** An unknown even record type in areas 0x0007 and 0x0008 stops the start; an odd one is passed over.
- **Commands.** The 0x07 range goes through `gz_api_precheck` (request ids, the pause) like the other API ranges; `chain_in_doubt` answers 409; the M5 gate is checked again at the confirm.
- **View.** A step's state comes from the chain view's answers once they have come, and from the journal before (after a start, or for an ended exit). An object whose id changes is first said gone under the old id.
- **A plan is the Live funding's only.** A plan whose funding outpoint is not the one the Live record holds (an earlier attempt's) is not offered: leave-alone answers 409 `no_exit_plan`, the view shows the factory without a plan, and the hand-off is tried again (reviews of P4, H1).
- **Preview and confirm (16.3).** The preview answers `preview_id` (32 hex: a tagged hash of the plan's funding outpoint and its steps' txids), `amount_sat_estimate` 0, `fee_sat_estimate` 0 and `blocks` (one a step at least). The confirm must carry the id of the plan held now (argument 14; else 410 `preview_expired`) and the amount (argument 16; else 422 `confirm_mismatch`).
- **Not yet (deferred, P4 in part).**
  - A Live factory whose hand-off failed and whose lobby has closed (`FUNDED_LATE` after the deadline) gets no plan: it fails closed, shown without a plan, leave-alone 409 `no_exit_plan`. Keeping the terms and the own path's finals in an exit-area record at the ack, and planning from it, is left for a later piece.
  - The TRUC-server duty (`exit.md` 5.9; 11.2 release blocker items 2 and 3): treating a server that refuses version 3 or a P2A spend as unusable for exits, keeping one known TRUC endpoint, and `chain_no_truc_server`. Not built; the release blocker stays open. Today the only sign is the engine's `exit_step_held_back` line.

## 7. One exit table for both roles (coordinator decision C420, 2026-12-09)

P4 (the member's exits) and P5 (the host's recovery) each built an exit slot. They are now one: P4's table in `exitslot.c` is the base, and the host's recovery runs in the same table as the node's host role. Not reviewed again yet.

- **Memory.** `gz_node_exit_size()` (one size for either role): the table of `GZ_NODE_EXIT_PLANS` `gz_xe_t`, then the host's part (`struct xs_hmem`, internal.h): the tree rebuild's work space and, for each entry, the host part (`xs_host_t`: the tree's build inputs saved as `exit_hold`, the signer's hold, the destination). The plan being made is the node's `xs_plan` for both roles.
- **Roles.** A member uses up to `GZ_NODE_EXIT_PLANS` entries (unchanged). A host with `exit_slots` (1 to `GZ_NODE_EXIT_SLOTS`) and an exit port uses that many entries, the D33 slot count; a host with exit memory and no slots runs no recovery engine, notes its factories as the host's (409 `host_factory`) and opens no hosted lobby (D33).
- **Budgets.** The engine's watch budget is the role's: `GZ_NODE_EXIT_WATCHES` (120) for a member, `GZ_NODE_EXIT_HOST_WATCHES` (191) per host slot. `GZ_NODE_MAX_WATCHES` is 128 plus the larger, 892. The worst step and the list (`GZ_NODE_LIST_ACTIONS` 2048) are the larger role's.
- **Commands.** Recover (`GZ_CMD_EXIT_RECOVER`, now 0x0703 beside leave-alone's 0x0701 and 0x0702) runs in the node's bracket as leave-alone does, so its request id is kept. At a member it answers 503 `exit_unavailable`.
- **Records and views.** A member refuses the host's records (`exit_hold`, `exit_destination`, `exit_release`) at load. A host's recovery shows no factory object of kind 4; the program reads it through `gz_node_exit_engine`.
- **Resume.** A member's exits resume before the lobbies, where P4 put them; a host's resume after the funding engine, one entry a call, where P5 put them.
