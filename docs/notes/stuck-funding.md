# Stuck fundings, host only (Slice 1.5 plan, P9)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Owner decision 17c (`docs/ux/decisions.md` 17c, its two refinements and review B of #108's correction); `spec/safety-rule.md` C1 and H16; `spec/exit.md` 5.7; `spec/local-api.md` 15.7; the Slice 1.5 plan's section 2.7 (S7) and piece P9.

## 1. What a stuck funding is, and what helps it

The funding is version 2 and its txid is fixed by the signed tree (H1, H16), so it is never replaced by fee. A funding that does not get mined at its rate is helped only by a child (CPFP). The child needs an output of the funding that the host can spend: the **speed-up handle**. It must be **host-keyed**: a keyless P2A on a version-2 funding would let anyone attach a large, low-fee child to it and pin the funding, griefing the host's bump and its deadline spend-back (review B of #108, M-1).

## 2. The handle is the change

The decision describes a "small P2TR output to a host key", added when no change is possible. On a version-2 funding such an output can be no smaller than the P2TR dust limit, 330 sat (Bitcoin Core's `IsDust` at the 3 sat/vB dust relay fee; an output below it makes the funding non-standard, and ephemeral dust needs a zero-fee parent). It is also the same size as the change output (43 bytes). So:

- change is possible exactly when the coins leave at least `fee(with two outputs) + 330` over the factory's amount;
- a separate 330-sat host-keyed output needs exactly the same.

Wherever the anchor fits, change fits, and change already is a host-keyed P2TR output (BIP 86, the wallet's change chain), spendable only by the host's wallet. Where change does not fit, no host-keyed output fits either: "add the anchor when no change is possible" never has a case to act on. A separate anchor beside change would only cost 330 sat and 43 vB more. **The handle is therefore the change**, at least 330 sat, and the setting decides whether a funding must have it.

This is reported as a design decision (section 6, item 1). It would be revisited if the funding became TRUC (version 3): a version-3 funding may carry a keyless P2A of 240 sat (or zero, as ephemeral dust), and TRUC limits the pinning a P2A allows; that alternative is to be considered before mainnet (decision 17c, item 5).

## 3. The setting

"Speed-up output on fundings", host only: not in the lobby terms, never sent to members, and members cannot object.

| Setting | A handle is required | When the coins cannot leave change |
|---|---|---|
| Auto (default) | at rates up to 1 sat/vB (1,000 sat/kvB) | refused at those rates (`funds_short`); allowed above them |
| Always | at every rate | refused |
| Never | never | allowed, with the warning when it applies |

Every plan **prefers change**: when a selection without change would pay but another coin would leave change, that coin is taken (`gzt_funding_request.prefer_change`, `wallet/tx`). An unknown setting is read as Always (fail closed). The funds check's dry run asks the same question as the plan (`gzt_funding_can_plan_handle`). In the program the setting is `--speed-up-output auto|always|never` (default auto); the API's setting is `local-api.md` 15.7.

At the program's default rate (0.1 sat/vB), Auto requires a handle, so nothing changes for a host that does not choose Never or a rate above 1 sat/vB.

## 4. The funding engine and the members

The engine's plan check (`plan_ok`) accepts the factory's output 0 alone, or with a P2TR output 1; anything else is refused as before (a third output, the factory's output twice, a non-P2TR second output). The spend-back is input 0 back to the wallet either way.

**No member check changes.** A member's checks read only the factory's output (C1; `core/tree/checks.c` C1 reads `funding_vout`; the funding engine's member side reads the output at `funding.vout`). `test_member_shapes` shows the member's verdict is the same (Live at burial, the same watches) for a funding with the factory's output alone, with change, and with a further output.

## 5. The warning, the speed-up and the waiting status

- **The warning** (decision 17c, second refinement): when the funding has no handle and its rate is at most twice the higher of the static relay floor (0.1 sat/vB) and the chain servers' current minimum fee. The program asks every chain server for `/v1/fees/recommended`'s `minimumFee` (mempool.space's route; the look-alike serves it; Blockstream's Esplora answers 404, which counts as no answer) and takes the higher answer (`gzp_chain_mempool_min`). It writes `funding-speed-up ... warning=yes|no` and, when it applies, `funding-warning code=no_speed_up_handle` with the owner's text. It never blocks: the plan stands. The rule is `gz_fund_stuck_warning`.
- **Speed up** is a child on the handle, sent with the funding as one package: what `--test-funding-child` does today (P6c), and what the API's speed-up call is to do (`local-api.md` 15.7).
- **The waiting status** is `gz_fund_wait_level`: N blocks since the acknowledgement's tip, M to the funding deadline; red at M ≤ 6, amber when N > 6, else normal.

## 6. Design decisions

1. **[DEVIATION] The speed-up handle is the change, not a separate anchor output.** Position: decision 17c (with review B of #108's correction) asks for a small host-keyed P2TR output added when no change is possible. Options: (a) a separate 330-sat P2TR output to a host key, beside or instead of change; (b) the change itself as the handle, with the setting deciding whether it is required; (c) a TRUC funding with a keyless P2A. Choice: (b). On a version-2 funding (a) fits exactly when change fits (section 2), so it adds 330 sat and 43 vB and never helps; (c) changes the funding's version, which 17c keeps for now. Revisit: a TRUC funding, or a policy change that lets a version-2 transaction carry a sub-dust output.
2. **[UNCLEAR] "Near the relay floor" for Auto is up to 1 sat/vB inclusive.** Position: "on near the relay floor, 0.1 to 1 sat/vB". Choice: a handle is required at rates ≤ 1,000 sat/kvB. Revisit: the owner's reading of "near".
3. **[UNCLEAR] "Within 2×" is inclusive**, and the floor is the static 0.1 sat/vB. A Core 29.0 node's 1 sat/vB floor reaches the rule through the servers' `minimumFee`. Revisit: if the owner means a fixed 1 sat/vB floor.
4. **[UNCLEAR] "Longer than normal" is 6 blocks** (about an hour) for amber; red at M ≤ 6 as the decision says. Revisit: the owner's figure, or one taken from the fee estimates.
5. **[OPTIONS] The servers' minimum is read at the plan, on the loop's own chain client, for a funding with no handle only.** It costs one request per server on that path. A worker-thread read would keep the loop free of the network. Revisit if the read is seen to slow the loop.

## 7. Not built yet (blanks to fill)

- The API: `speed_up_output` in `/api/v1/host/setup`, the lobby object's `speed_up` and `waiting`, and the speed-up preview and call (`local-api.md` 15.7). The program answers `not_in_this_release` for them.
- The waiting status in the views for host and members (the rule is built and tested; the views do not carry it yet).
- The funds check's `need_sat` still counts the change's dust floor for every setting; under Never it can show 330 sat more than a plan needs. The answer (short or not) is the dry run's and is right.
