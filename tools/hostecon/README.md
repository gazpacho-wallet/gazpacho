# Host economics model (HOST-ECONOMICS.md)

`model.py` is the read-only model behind `docs/design-2026-12/HOST-ECONOMICS.md`: what a host (LSP) locks per member
in a solo-tree factory, split into working capital (the receiving room, which earns) and overhead (security costs
only); what the host and the member each spend a month on overhead; overhead against channel value, earnings and
balance; and the smallest starter channel that keeps overhead under 1% / 2% / 5% a year; and a fee-weighted year from
FEE-TIMING.md's (#368) measured fee bands.
Standard library only; no network, no data files. Run with `python3 -I`.

- `python3 -I tools/hostecon/model.py`: every table of the document's sections 3, 4 and 5 (A to M), in about 6 seconds (the test takes
  about 8 to 12).
- `--one N F BTC`: one factory of N members at a market of F sat/vB, priced at BTC in USD.
- `--channel SAT`, `--R SAT_PER_VB`, `--straggle P`, `--ownexit P`: change the inputs.
- `--check`: the self-checks (SOLO-A, SOLO-RT, P(R), path sizes, working capital plus overhead equals the lock, the
  overhead shares falling as the channel grows).

CTest `hostecon_model` (`tests/tools/test_hostecon.py`) runs the checks and fails when a table row the model prints is
missing from the document, so a change to a formula or an assumption must update both.
