# Claim-safety model (CLAIM-SAFETY.md)

Small read-only scripts behind `docs/design-2026-12/CLAIM-SAFETY.md`. They read a saved copy of mempool.space's
`/api/v1/mining/blocks/fee-rates/{3m,3y,all}` (JSON) and fetch nothing. Treat the data as untrusted; run with `python3 -I`.

- `market.py <json> <start_ts|-> <margin>`: draft 1's fixed-R table.
- `byyear.py`, `adaptive.py`: draft 1's per-year and per-factory tables.
- `costs.py`: locked capital, path fees and spike costs (sizes in its header).
- `round1.py <json> <start_ts|-> 1|2`: part 1, the member's own route on re-centred points with three estimators, per episode; part 2, the host-goes-first floors per 30-day life.
- `adapt_r1.py <json> <start_ts|->`: R per factory on re-centred points, three estimators, episodes.
- `floor_r2.py <json> <start_ts|->`: fix round 2, the small-payment floor rules against each life's need, and the burn bound.
- `wayout.py <json> <start_ts|-> [label]`: `CLAIM-WAYOUT.md` 3.2, exposure by payment size for a coinless ladder and for rungs backed by X sat (the member's balance or a coin; flat, or capped at k × p), the hooked top rung's worst case, at D = 144 and 288; the per-member floor's P(k); the last 90 days' floor; the worst-case backed fees.

2017 onward: start_ts 1483228800.
