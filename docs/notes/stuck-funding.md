# Stuck fundings, host only (Slice 1.5 plan, P9)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Owner decision 17c (`docs/ux/decisions.md` 17c, its two refinements and review B of #108's correction); `spec/safety-rule.md` C1 and H16; `spec/exit.md` 5.7; `spec/local-api.md` 15.7; the Slice 1.5 plan's section 2.7 (S7) and piece P9.

## 1. What a stuck funding is, and what helps it

The funding is version 2 and its txid is fixed by the signed tree (H1, H16), so it is never replaced by fee. A funding that does not get mined at its rate is helped only by a child (CPFP). The child needs an output of the funding that the host can spend: the **speed-up handle**. It must be **host-keyed**: a keyless P2A on a version-2 funding would let anyone attach a large, low-fee child to it and pin the funding, griefing the host's bump and its deadline spend-back (review B of #108, M-1).

## 2. The handle is the change

The decision describes a "small P2TR output to a host key", added when no change is possible. On a version-2 funding such an output can be no smaller than the P2TR dust limit, 330 sat (Bitcoin Core's `IsDust` at the 3 sat/vB dust relay fee; an output below it makes the funding non-standard, and ephemeral dust needs a zero-fee parent). It is also the same size as the change output (43 bytes). So:

- change is possible exactly when the coins leave at least `fee(with two outputs) + 330` over the factory's amount;
- a separate 330-sat host-keyed output needs exactly the same.

Wherever the anchor fits, change fits, and change already is a host-keyed P2TR output (BIP 86, the wallet's change chain), spendable only by the host's wallet. Where change does not fit, no host-keyed output fits either: "add the anchor when no change is possible" never has a case to act on. A separate anchor beside change would only cost 330 sat and 43 vB more. **The handle is therefore the change** when the change can pay a child, and the setting decides when a funding is to have one.

**A handle must pay a child** (review B of #156, M-1). Fitting 330 sat is not enough: the only child the host builds spends the change whole, one input to one P2TR output by the key path (111 vB), and its output must itself be at least 330 sat, so a 330-sat change could pay no fee at all. The change counts as a handle only when that child can lift the funding and itself, together, to the funding's **fee ceiling** (ten times the funding's rate: the most the host's wallet accepts paying for this funding) and keep 330:

    least = 330 + max(0, ⌈ceiling × (funding vsize + 111) / 1000⌉ − funding fee)

(`gzt_funding_handle_min`, `wallet/tx`; one formula for the wallet's selection and the program's verdict). At 0.1 sat/vB with one input, the ceiling is 1 sat/vB and `least` is 330 + 265 − 16 = 579 sat. Change from 330 to `least` − 1 is still made (it is the host's money) but is no handle: the plan logs `handle=none`, and the warning applies.

This is reported as a design decision (section 6, item 1). It would be revisited if the funding became TRUC (version 3): a version-3 funding may carry a keyless P2A of 240 sat (or zero, as ephemeral dust), and TRUC limits the pinning a P2A allows; that alternative is to be considered before mainnet (decision 17c, item 5).

## 3. The setting

"Speed-up output on fundings", host only: not in the lobby terms, never sent to members, and members cannot object.

| Setting | A handle is wanted | When the coins cannot leave one |
|---|---|---|
| Auto (default) | at rates up to 1 sat/vB (1,000 sat/kvB) | the funding is made without; warned |
| Always | at every rate | the funding is made without; warned |
| Never | never | the funding is made without; warned when near the floor |

Every plan **prefers change**: when a selection without change would pay but another coin would leave change, that coin is taken (`gzt_funding_request.prefer_change`, `wallet/tx`). When a handle is wanted, the first selection looks for change of at least `least` (`gzt_funding_request.handle_rate`, the funding's ceiling), taking another coin for it when one can; when none can, the selection without that need is used. **No setting refuses a plan** (decision 17c: the preview "warns plainly"; review B of #156, M-2): the funds check answers `funds_short` only when the coins cannot pay the funding at all. An unknown setting is read as Always (fail closed: a handle wanted, so the warning). The funds check's dry run asks the same question as the plan (`gzt_funding_can_plan_handle`, with the same handle rate). In the program the setting is `--speed-up-output auto|always|never` (default auto); the API's setting is `local-api.md` 15.7.

## 4. The funding engine and the members

The engine's plan check (`plan_ok`) accepts the factory's output 0 alone, or with a P2TR output 1; anything else is refused as before (a third output, the factory's output twice, a non-P2TR second output). The spend-back is input 0 back to the wallet either way.

**No member check changes.** A member's checks read only the factory's output (C1; `core/tree/checks.c` C1 reads `funding_vout`; the funding engine's member side reads the output at `funding.vout`). `test_member_shapes` shows the member's verdict is the same (Live at burial, the same watches) for a funding with the factory's output alone, with change, and with a further output.

## 5. The warning, the speed-up and the waiting status

- **The warning** (decision 17c, second refinement): when the funding has no handle, and one was wanted (the setting) or its rate is at most twice the higher of the static relay floor (0.1 sat/vB) and the chain servers' current minimum fee. The program asks every chain server for `/v1/fees/recommended`'s `minimumFee` (mempool.space's route; the look-alike serves it; Blockstream's Esplora answers 404, which counts as no answer) and takes the higher answer (`gzp_chain_mempool_min`). It writes `funding-speed-up ... warning=yes|no` and, when it applies, `funding-warning code=no_speed_up_handle` with the owner's text. It never blocks: the plan stands. The rule is `gz_fund_stuck_warning`.
- **Speed up** is a child on the handle, sent with the funding as one package: what `--test-funding-child` does today (P6c), and what the API's speed-up call is to do (`local-api.md` 15.7).
- **The waiting status** is `gz_fund_wait_level`: N blocks since the acknowledgement's tip, M to the funding deadline; red at M ≤ 6, amber when N > 6, else normal.

## 6. Design decisions

1. **[DEVIATION] The speed-up handle is the change that can pay a child, not a separate anchor output.** Position: decision 17c (with review B of #108's correction) asks for a small host-keyed P2TR output added when no change is possible. Options: (a) a separate 330-sat P2TR output to a host key, beside or instead of change; (b) the change itself as the handle, with the setting deciding when one is wanted; (c) a TRUC funding with a keyless P2A. Choice: (b). On a version-2 funding (a) fits exactly when change fits (section 2), so it adds 330 sat and 43 vB and never helps; (c) changes the funding's version, which 17c keeps for now. A handle counts only when it can pay a child (item 6). Revisit: a TRUC funding, a policy change that lets a version-2 transaction carry a sub-dust output, or members bumping the funding (17c item 4, "for later"; register row 193 gives anyone with an economic interest the right to pay through a P2A).
2. **[UNCLEAR] "Near the relay floor" for Auto is up to 1 sat/vB inclusive.** Position: "on near the relay floor, 0.1 to 1 sat/vB". Choice: a handle is wanted at rates ≤ 1,000 sat/kvB. Revisit: the owner's reading of "near".
3. **[UNCLEAR] "Within 2×" is inclusive**, and the floor is the static 0.1 sat/vB. A Core 29.0 node's 1 sat/vB floor reaches the rule through the servers' `minimumFee`. Revisit: if the owner means a fixed 1 sat/vB floor.
4. **[UNCLEAR] "Longer than normal" is 6 blocks** (about an hour) for amber; red at M ≤ 6 as the decision says. Revisit: the owner's figure, or one taken from the fee estimates.
5. **[OPTIONS] The servers' minimum is read at the plan, on the loop's own chain client, for a funding with no handle only.** It costs one request per server on that path. A worker-thread read would keep the loop free of the network. Revisit if the read is seen to slow the loop.
6. **[UNCLEAR] A handle is change a one-input, one-output child can spend to lift the package to the funding's fee ceiling (ten times its rate), keeping 330 sat** (review B of #156, M-1). Position: 17c says the output must let the host bump; it gives no amount. Options: (a) a least amount, as here; (b) an exogenous child, the handle plus another confirmed wallet coin, with "has a handle" also requiring such a coin (row 193: the party with the interest pays from its own coins). Choice: (a): it is decided at the plan from the plan alone, needs no second coin kept back, and matches the child the program builds; the ceiling is the rate the host has already accepted for this funding. Revisit: the owner's target rate for a bump, the API's speed-up call (which may add coins, so (b)), or a market far above ten times the funding's rate.
7. **[DEVIATION] No setting refuses a funding without a handle; Auto and Always warn** (review B of #156, M-2). Position: 17c: the preview "warns plainly"; the round-1 build refused under Auto at ≤ 1 sat/vB and under Always, answered as `funds_short`. Options: refuse (fail closed) with its own code; warn and plan. Choice: warn and plan, under every setting, as 17c says; the funding deadline's spend-back is the recovery when it does stick, and the coins stay the host's. Revisit: if the owner wants Always to refuse (then with its own code, not `funds_short`).

## 7. Speed up through the local API (job speedup, 2026-12-24)

The waiting status and Speed up are wired (`spec/local-api.md` 15.7.1; `program/speedup.c`):

- **The rule.** Once members signed, the funding's txid must not change: the tree spends its output 0. Speed up is a child on the handle only; a second Speed up replaces the child, never the funding. The core's gate `gz_fund_speedup_check` (`core/funding/speedup.c`) is asked about every transaction the call would send: one that spends any input of the funding (an RBF bump, the spend-back), the factory's output, or anything but the handle alone, is refused (`speed_up_refused`) before it is kept or sent. `tests/funding/test_speedup_gate.c` and `hostile_speedup_refusals` test it.
- **The child's sums** are `gzt_cpfp_plan_child` (`wallet/tx/src/cpfp.c`): the package at the asked rate, at least 0.1 sat/vB of its own, the change keeping 330 sat, the ceiling ten times the funding's rate, and BIP 125's rules when it replaces an earlier child (1 sat/vB incremental).
- **Restart.** The child is kept in `fundchild.gzc` (synced, with a SHA-256 trailer) before it is sent, and sent again with its funding each block until the funding confirms, the deadline passes or the factory ends.
- **The signer.** The release build has no signer purpose for the child (the allow list of `tools/check-signer-boundary.sh` must not grow without the owner): it answers `not_in_this_release` (`signer_cpfp_purpose`); the test build signs through its test spend path. D-speedup-1.

## 8. Not built yet (blanks to fill)

- The release build's signing of the child: a signer purpose for it, the owner's call (D-speedup-1).
- The funds check's `need_sat` still counts the change's dust floor for every setting; it can show 330 sat more than a plan needs. The answer (short or not) is the dry run's and is right.
- The funding deadline's spend-back spends input 0 and does not count a child already sent on the handle (review A of #156, L-1): the child falls out with the funding (D-speedup-11).
- The servers' minimum is read with the chain client's defaults (up to 15 s × 3 attempts a server) on the loop; the Speed up estimate is cached per tip and minute.
- The factory detail's `funding_wait` part waits for the factory detail itself (job factview).
