# tools/grief

`model.py` prices the vectors of `docs/design-2026-12/GRIEFING-AUDIT.md`: forced exits, I-2 stalls, stragglers, mass straggling, Sybil seats, the host's write-off threshold, slot and liquidity jamming, and update spam against towers, at 1 / 5 / 20 / 100 sat/vB. Its on-chain cost functions reproduce PR #367's `tools/hostecon/model.py`, and `--check` asserts #367's table 3.2 to the sat.

```
python3 -I tools/grief/model.py            # the document's tables
python3 -I tools/grief/model.py --check    # self-checks
python3 -I tests/tools/test_grief.py       # CTest grief_model: the document equals the model
```

Standard library only; no network, no data files.
