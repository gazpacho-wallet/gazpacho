# tools/grief

`model.py` prices the vectors of `docs/design-2026-12/GRIEFING-AUDIT.md`: forced exits, I-2 stalls, stragglers, mass straggling, Sybil seats, the host's write-off threshold and the trimmed write-off (its loop, and the redesigned M12), slot and liquidity jamming, update spam against towers and the public tower's whole budget, and #369's cover drain, at 1 / 5 / 20 / 100 sat/vB. Its on-chain cost functions reproduce PR #367's `tools/hostecon/model.py` at commit 08e3a6b4 (`HE_PIN`), and `--check` asserts that commit's tables 3.2 and 2.9 to the sat. Table I prices M12 (round 5) for honest members and attackers when the seat has other pending payments.

```
python3 -I tools/grief/model.py            # the document's tables
python3 -I tools/grief/model.py --check    # self-checks
python3 -I tests/tools/test_grief.py       # CTest grief_model: the document equals the model
```

Standard library only; no network, no data files.
