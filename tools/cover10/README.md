# Host cover for 1.0 (COVER-1.0.md)

`model.py` prints every table in `docs/design-2026-12/COVER-1.0.md`. Python 3.9+ standard library only; run with `python3 -I`.

- `python3 -I tools/cover10/model.py`: arithmetic only (the allowance's sizes, a rung split, the host's cost, the attack payoffs, the no-retain timeout, build sizes).
- `python3 -I tools/cover10/model.py <frall.json> <fr3y.json>`: also the fee-history tables (levels by year, the four zones, per-life exposure, settle-later). The inputs are saved copies of mempool.space's `/api/v1/mining/blocks/fee-rates/all` and `/3y`; treat them as untrusted. Nothing is fetched.
- `python3 -I tools/cover10/model.py --check`: self-checks.
