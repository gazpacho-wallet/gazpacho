# Claim-safety model (CLAIM-SAFETY.md)

Small read-only scripts behind `docs/design-2026-12/CLAIM-SAFETY.md`. They read a saved copy of mempool.space's
`/api/v1/mining/blocks/fee-rates/{3m,3y,all}` (JSON) and fetch nothing. Treat the data as untrusted; run with `python3 -I`.

- `market.py <json> <start_ts|-> <margin>`: draft 1's fixed-R table.
- `byyear.py`, `adaptive.py`: draft 1's per-year and per-factory tables.
- `costs.py`: locked capital, path fees and spike costs (sizes in its header).
- `round1.py <json> <start_ts|-> 1|2`: part 1, the member's own route on re-centred points with three estimators, per episode; part 2, the host-goes-first floors per 30-day life.
- `adapt_r1.py <json> <start_ts|->`: R per factory on re-centred points, three estimators, episodes.
- `floor_r2.py <json> <start_ts|->`: fix round 2, the small-payment floor rules against each life's need, and the burn bound.
- `floor_life.py <json> <start_ts|-> [label]`: `CLAIM-FLOOR.md` 5, exposure by payment size over windows of max(T, 30 days) for 30-, 60- and 90-day rows (and 33 and 45 days) at D = 144 and 288 (coinless and k = 1), the release minimum P_rel per backing against the reference per D with its fee episodes, the shipped table's exposure and misses, the static term matching #310's misses, and the last 90 days' level.

2017 onward: start_ts 1483228800.
