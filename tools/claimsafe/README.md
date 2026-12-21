# Claim-safety model (CLAIM-SAFETY.md)

Small read-only scripts behind `docs/design-2026-12/CLAIM-SAFETY.md`. They read a saved copy of mempool.space's
`/api/v1/mining/blocks/fee-rates/{3m,3y,all}` (JSON) and fetch nothing. Treat the data as untrusted; run with `python3 -I`.

- `market.py <json> <start_ts|-> <margin>`: draft 1's fixed-R table.
- `byyear.py`, `adaptive.py`: draft 1's per-year and per-factory tables.
- `costs.py`: locked capital, path fees and spike costs (sizes in its header).
- `round1.py <json> <start_ts|-> 1|2`: part 1, the member's own route on re-centred points with three estimators, per episode; part 2, the host-goes-first floors per 30-day life.
- `adapt_r1.py <json> <start_ts|->`: R per factory on re-centred points, three estimators, episodes.
- `floor_r2.py <json> <start_ts|->`: fix round 2, the small-payment floor rules against each life's need, and the burn bound.
- `future.py`: `CLAIM-FUTURE.md`, arithmetic only (no fee data): the host's cost per incident, the fund's outlay per incident and per year, the colluders' break-even with and without the path, and the host allowance's size, rung split and forcing-the-close payoffs.
- `rrec.py <json> <start_ts>`: `R-RECONCILE.md`, fixed R and rules for R against the payout at E with no top-up, and what R costs per vbyte against the market; the payout's waits (percentiles, fee-spike lives) and the burn per forced exit per rule; a fee-paying tower bumping the payout on the Normal preset.

2017 onward: start_ts 1483228800.
