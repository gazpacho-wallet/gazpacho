# Claim-safety model (CLAIM-SAFETY.md)

Small read-only scripts behind `docs/design-2026-12/CLAIM-SAFETY.md`. They read a saved copy of mempool.space's
`/api/v1/mining/blocks/fee-rates/{3m,3y,all}` (JSON) and fetch nothing. Treat the data as untrusted; run with `python3 -I`.

- `market.py <json> <start_ts|-> <margin>`: draft 1's fixed-R table.
- `byyear.py`, `adaptive.py`: draft 1's per-year and per-factory tables.
- `costs.py`: locked capital, path fees and spike costs (sizes in its header).
- `round1.py <json> <start_ts|-> 1|2`: part 1, the member's own route on re-centred points with three estimators, per episode; part 2, the host-goes-first floors per 30-day life.
- `adapt_r1.py <json> <start_ts|->`: R per factory on re-centred points, three estimators, episodes.
- `floor_r2.py <json> <start_ts|->`: fix round 2, the small-payment floor rules against each life's need, and the burn bound.
- `norefuse.py <json> <start_ts|->`: NO-REFUSALS.md, the five-payment example by backing policy (D = 144), the worst cases at a sustained stretch, the worst case per incident (p_min − 1) by D and lifetime row, P_prot per floor, the backing guard's bound, the outside coin's sizes, the floor by factory length (A1b) and who D-norefuse-14 (b) would refuse; it prints its input's sha256 and span first.

2017 onward: start_ts 1483228800.
