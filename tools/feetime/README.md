# Fee timing (FEE-TIMING.md)

Read-only scripts behind `docs/design-2026-12/FEE-TIMING.md`. They read saved copies of public mempool.space data and print markdown tables. Only `fetch_blocks.py` touches the network. Treat the data as unverified input and run every script with `python3 -I`. Python 3.9+ standard library only.

- `fetch_blocks.py <out.csv> <first> <last> [stride] [workers]`: block-level medians and fee ranges from `/api/v1/blocks/<h>` (15 blocks a call; one chunk in every `stride`); resumable.
- `usd.py`: section 1, the reserves in dollars (arithmetic only).
- `regimes.py <frall.json> <blocks.csv> [fr3y.json]`: section 2, the share of time above each rate, the longest stretches, L72 (at L and 2L), how long stretches last (for M_spike), the spike catalogue, and the four burn zones of a payment at the 50,000 and 78,000 floors (below L, L to 4L/3, 4L/3 to 2L, above 2L; 2f).
- `season.py <blocks.csv> [first_year last_year]`: section 3, the hour-of-week heatmaps (ET and UTC), the stability by year, the spike onsets (raw, held for 3 chunks, and merged into episodes), the saving from scheduling (ET and UTC windows), the payouts at R and the aim of E.
- `monitor.py <blocks.csv> <stats.json> <frall.json>`: section 4, `classify()` and `classify_servers()` (the five levels, on the higher reading of the counted servers), `Monitor` (the 144-block drop), `payment_exposure()` (the per-payment alert at L and 2L, with the early stage on L6), persistence (state and fresh crossings), and the mempool-depth warning on the block-level time base (episodes, 95% intervals).
- `common.py`: the shared loaders.

2017 onward: first height 446033 (start_ts 1483228800).
