# Host cover for 1.0 (COVER-1.0.md)

`model.py` prints every table in `docs/design-2026-12/COVER-1.0.md`. Python 3.9+ standard library only; run with `python3 -I`.

- `python3 -I tools/cover10/model.py`: every table, from `feeseries.csv`: what keeping a withheld payment costs a host today (on its commitment; a mining, pool-paying or first-seen host; on the member's own commitment, with a crude frequency), the allowance's sizes, a rung split, B2's host cost, the attack payoffs, N's griefing and honest cost, the options compared, build sizes, levels by year, the four zones, how often fees take most of a small payment, per-life exposure with the host's cost, the destroy's stretch, settle-later; and section M (round 3): capped cover's levels and what the member keeps, liquidity, the drain, the zones by year for each F, per-life shares, settle-later and the combinations; budget B counting only payments with signed rungs (M4b), held payments and liquidity (M5b) and the 2025-2026 lives alone (M6b). About 40 seconds.
- `feeseries.csv`: `avgHeight`, `timestamp` and `avgFee_50` from saved copies of mempool.space's `/api/v1/mining/blocks/fee-rates/all` (from 2017) and `/3y` (from 2024), fetched 2026-12-20; the header names the source files' sha256.
- `python3 -I tools/cover10/model.py <all.json> <3y.json>`: the same tables from other saved copies (untrusted input, only read). Nothing is fetched.
- `python3 -I tools/cover10/model.py --check`: self-checks.
