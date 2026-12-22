# LSP viability model (LSP-VIABILITY.md)

`model.py` is the read-only model behind `docs/design-2026-12/LSP-VIABILITY.md`. It breaks the host's overhead per
member down item by item, runs the sensitivity cases, and compares the factory with one plain Lightning channel per
user, with the same users. It lists the prices LSPs publish today, revenue examples and host tiers, and gives the
charge per member per month that breaks even or earns 10% / 20% on capital. It imports
`tools/hostecon/model.py` (#367) for every factory size, fee and per-event cost, so the two models share their
numbers. With #367's assumptions it reproduces #367's figures exactly, and its self-checks confirm that.
Standard library only; no network, no data files. Run with `python3 -I`.

- `python3 -I tools/lspbiz/model.py`: every table of the document (A to O).
- `--check`: the self-checks, #367's included.
- `--channel SAT`, `--straggle P`, `--ownexit P`: change #367's inputs.

CTest `lspbiz_model` (`tests/tools/test_lspbiz.py`) runs the checks. It fails when a table the model prints differs
from the document's table under the same section.
