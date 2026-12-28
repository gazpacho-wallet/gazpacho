# Solo-4 part 2: the parts, and the dangers of the first

SAFE lane. Branch `solo4-end-date-walk`. Part 1 (the procedure as a library, `core/exit/exit_solo.c`) merged with #350.
Built on tentative owner decisions; #350's rulings 30 to 34 wait for the owner, so each money choice below is one constant or one function.

## The parts, in order (each at most about 2,000 changed lines)

| # | Part | Stands alone because |
|---|---|---|
| **2a (this one)** | **The end-date walk in the exit engine**: the solo path plan and held payouts, one decision per block, `exit_spend` what 3 and 5, `payout_hold` batches, the person's preview and confirm as engine calls. Library, tests, model test, hostile HH-34, mutants | A caller must switch it on (`gz_xe_solo_on`), and none does. An engine without it refuses a solo plan and a solo record. The load refusal and the zero-balance gate are untouched |
| 2b | The locked watcher and the bundle: `exit_bundle.c` holds a solo factory's payouts with no leaf transaction, and pushes them with the anchor-only child | It only writes and reads bytes 2a accepts; a solo factory still cannot be loaded |
| 2c | Leaving before the end date: `exit_force.c` places a solo path (no leaf kickoff, no spare), the member's own path start, RS-4 forcing | Until then the engine refuses a start by the person on a solo plan |
| 2d | The node: the fee help setting stored, the servers' answers handed to 2a, `gz_xe_solo_on` called under the test profile only, attention items and events | Reached by no release program: the load refusal still stands |
| 2e | The program: `GET exit/held`, preview, `end-hold` (`local-api.md` 16.3a), the setting's API, screens | Handlers answer `not_held` with no solo factory |
| 2f | The tests on a real saved factory (RS-3c, RS-3g, RS-3i, RS-4), then **last** the flip of the load refusal (`RULE:SOLO_NOT_LOADED`) and what the zero-balance gate says of a solo tree | One small change, and only after everything above is merged |

If the next part never comes, main holds library code that no program calls, exactly as after #350.

## The dangers, and what the member still has

Figures: four members at R = 0.1 sat/vB, a member's output 100,380 or 100,379 in the distribution, 100,253 in a tree payout, 100,000 in the channel payout.
A payout has no expiry: it stays valid at every block after E, so a delay costs time, never the balance. The most any child takes is 25% of that output (Normal: 10% and 10,000 sat).

| Danger | The answer | What the member gets, and by when |
|---|---|---|
| **A push replaced or dropped** | The due payout is pushed at **every** block with the child the wallet holds, whatever the last answer was: no back-off. The same bytes, never a second child at the same fee | The payout in full less the child, in the first block that takes the package |
| **A reorganisation across E** | Below E nothing is sent, and no transaction of the path ever is. Back at E the walk starts again from the top; a payout that left the chain is due again, its child and H kept | The same payout, again pushed at the first block at or above E |
| **A restart at every save** | Child, H and own txids are in one save, before the first broadcast. A start reads back the child, H, the live hold and the block the last child was signed at, so the wait before a raise goes on | As without restarts. Only the two-block clock of a conflict that is not yet a hold starts again |
| **A block source that lies or is late** | Late: with a watch unanswered nothing new is decided, but what was already sent is pushed again. Lying about a spend of a path output: said once, **never an end**, and the payout goes on. Two of the wallet's own servers must agree before a conflict counts; no lie stops a push. A source that says "synced" but keeps quiet about a reorganisation: the walk ends only by the depth the source told, never by one counted from its tip | The payout, from the first honest answer on. Nothing is spent on a lie beyond the automatic limit |
| **Fees above the plan** | The automatic child pays at most L (share, sats, ceiling); above it the person is asked, and the payout keeps being pushed | The payout less at most L once fees fall to it, or at once if the person pays up to 25% |
| **The host broadcasts an old kickoff at the same time** | In a mempool it is a competitor: hold, one alert, the distribution pushed on. Confirmed: down one level in the same block's decision, and the next payout goes | The distribution, or the payout one level down (100,253, then 100,000), one block after each host transaction confirms |
| **Two members' payouts in one transaction, one held** | A transaction has room for one child. A sibling's child that gets it mined is no conflict and costs this member nothing; one too small is a hold after two servers agree. Each child can take only from its own signer's output | Its own full output when the sibling's child mines it, else its output less its own child |

**The race after the end date.** A member's balance b is safe whoever wins: the host's commitment pays it b, the channel payout pays the whole output. So the wallet bids only for the difference, the host's penalty: the automatic child in a channel race is at most (channel payout less b), nothing when b is not known, and with b nearly the whole output the wallet pays nothing at all. The person may choose to pay more: up to the penalty when b is known, up to 25% when it is not. One function: `gz_xe_solo_race_cap`.

## Where the rules come from

- The designer, delvingbitcoin 1143 post 26: a timeout transaction pays the clients; they "can trivially fee-bump" it; the LSP must publish and pay for its side before the timeout "or else it risks loss of all funds" there. 1242 post 1: such a transaction at every tree output, and on the channel's funding output.
- `spec/exit.md` 3.1a and 6.4a (the walk, the limits, holds, the 25% bound), `spec/journal.md` 9.1 and 9.4 (the records), `docs/design-2026-12/SOLO-TREE.md` 5 and 6.
- The race rule: the owner's decisions of December 2026 on races after the end date.
