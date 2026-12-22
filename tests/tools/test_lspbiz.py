#!/usr/bin/env python3
"""Test for tools/lspbiz/model.py, the LSP viability model.

    python3 -I tests/tools/test_lspbiz.py

Runs the model's self-checks (which include #367's: it imports tools/hostecon/model.py and must
reproduce its 319 sat a month at 16 members, 5 sat/vB and $100k), then checks that each table the
model prints (headings A to O) is exactly the table under its section of
docs/design-2026-12/LSP-VIABILITY.md, so the document cannot drift from its model. Also checks a
few properties: sharing paths never costs more tree than each straggler alone, cheap hours never
raise a month, a higher return needs a higher charge.
Standard library only; no network.
"""
import importlib.util
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "lspbiz", "model.py")
DOC = os.path.join(ROOT, "docs", "design-2026-12", "LSP-VIABILITY.md")
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


def run(*args):
    return subprocess.run([sys.executable, "-I", TOOL, *args], capture_output=True, text=True)


r = run("--check")
check(r.returncode == 0 and "checks passed" in r.stdout, "model self-checks pass")

r = run()
check(r.returncode == 0, "model prints its tables")
doc = open(DOC, encoding="utf-8").read().splitlines()


def model_tables(out):
    tabs, cur = {}, None
    for ln in out.splitlines():
        if ln.startswith("## ") and ln[4:5] == ".":
            cur = ln[3]
            tabs[cur] = []
        elif cur and ln.startswith("|") and not ln.startswith("|---"):
            tabs[cur].append(ln)
    return tabs


def doc_tables(heading):
    at = next((i for i, ln in enumerate(doc) if ln.startswith(heading)), None)
    if at is None:
        return []
    out = []
    for ln in doc[at + 1:]:
        if ln.startswith("#"):
            break
        if ln.startswith("|") and not ln.startswith("|---"):
            out.append(ln)
    return out


SECTIONS = {"A": "### 1.1 ", "B": "### 1.2 ", "C": "### 1.3 ", "D": "### 1.4 ", "N": "### 1.5 ",
            "E": "### 2.1 ", "F": "### 2.2 ", "G": "### 2.3 ", "H": "### 3.1 ", "I": "### 4.1 ",
            "J": "### 4.2 ", "K": "### 4.3 ", "L": "### 4.4 ", "O": "### 4.5 ", "M": "### 4.6 "}
tabs = model_tables(r.stdout)
check(sorted(tabs) == sorted(SECTIONS), f"the model prints tables {''.join(sorted(tabs))}")
for letter, heading in SECTIONS.items():
    got, want = doc_tables(heading), tabs.get(letter, [])
    check(got == want and want, f"section '{heading.strip()}' holds exactly the model's table {letter} "
          f"({len(want)} rows)" + ("" if got == want else f"; first difference at row "
          f"{next((i for i, (a, b) in enumerate(zip(got, want)) if a != b), min(len(got), len(want)))}"))

sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location("lspbiz_model", TOOL)
M = importlib.util.module_from_spec(spec)
spec.loader.exec_module(M)
H = M.H

fx = M.make(16, 5)
check(round(H.host_overhead(fx, 5, 100_000)["total"]) == 319, "#367's 319 sat a month is reproduced")
check(abs(M.host_month(fx, 20, 1e5, shared=False, cheap=0.16)["total"]
          - H.host_overhead(fx, 20, 1e5, sched=0.16)["total"]) < 1e-6,
      "cheap hours match #367's nightly window exactly with paths unshared")
for tier, (join, monthly) in M.DEFAULTS.items():
    check(join / M.TENURE_MONTHS + monthly >= M.tier_charge(tier, 5, 1e5, 0),
          f"{tier}: the proposed defaults break even at 5 sat/vB, $100k, no routing")
    check(join >= M.make(M.TIERS[tier]["members"], 1).straggler(1),
          f"{tier}: the up-front joining fee pays one calm-market forced exit (D-grief-1)")
check(abs(M.host_month(fx, 5, 1e5, shared=False)["total"] - H.host_overhead(fx, 5, 1e5)["total"]) < 1e-6,
      "with paths unshared and no cheap hours, the month is #367's exactly")
for n in (4, 16, 64, 256):
    for f in (1, 5, 20, 100):
        fx = M.make(n, f)
        for p in (0.005, 0.02, 0.05, 0.25):
            sh = M.stragglers_shared(fx, f, p)
            check(sh["tree"] <= p * fx.path_cost(f) + 1e-9,
                  f"{n} members at {f}, stragglers {p:.1%}: shared paths cost at most each alone")
        a, b = M.host_month(fx, f, 1e5)["total"], M.host_month(fx, f, 1e5, cheap=0.26)["total"]
        check(b <= a, f"{n} members at {f}: cheap hours never raise the month")
        lo = M.host_month(fx, f, 1e5, straggle=0.005)["total"]
        hi = M.host_month(fx, f, 1e5, straggle=0.05)["total"]
        check(hi > lo, f"{n} members at {f}: more stragglers, more overhead")
for tier in M.TIERS:
    for f in (1, 5, 20):
        c = [M.tier_charge(tier, f, 1e5, r) for r in (0, 0.1, 0.2)]
        check(c == sorted(c), f"{tier} at {f}: a higher return needs a higher charge")
        check(M.tier_charge(tier, f, 1e5, 0.1, yield_=0.04) < c[1],
              f"{tier} at {f}: routing income lowers the charge")

r = run("--bogus")
check(r.returncode == 2, "an unknown option is refused")

if failures:
    print(f"{len(failures)} failure(s)")
    sys.exit(1)
print("all passed")
