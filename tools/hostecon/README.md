# Host economics model (HOST-ECONOMICS.md)

`model.py` is the read-only model behind `docs/design-2026-12/HOST-ECONOMICS.md`: what a host (LSP) locks per member
in a solo-tree factory, what it spends per event, its cost of capital, and the break-even charge per member per month.
Standard library only; no network, no data files. Run with `python3 -I`.

- `python3 -I tools/hostecon/model.py`: every table of the document's section 3.
- `--one N F BTC`: one factory of N members at a market of F sat/vB, priced at BTC in USD.
- `--channel SAT`, `--R SAT_PER_VB`, `--straggle P`, `--ownexit P`: change the inputs.
- `--check`: the self-checks (SOLO-A, SOLO-RT, P(R), path sizes).

CTest `hostecon_model` (`tests/tools/test_hostecon.py`) runs the checks and fails when a table row the model prints is
missing from the document, so a change to a formula or an assumption must update both.
