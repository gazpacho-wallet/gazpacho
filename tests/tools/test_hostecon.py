#!/usr/bin/env python3
"""Test for tools/hostecon/model.py, the host economics model.

    python3 -I tests/tools/test_hostecon.py

Runs the model's self-checks (the solo tree's funding against SOLO-A and
SOLO-RT, P(R), the path sizes), then checks that every table row the model
prints appears verbatim in docs/design-2026-12/HOST-ECONOMICS.md, so the
document cannot drift from its model. Also checks a few properties a change
to the model must keep: the lock grows with R, forcing never costs less than
the prepaid path, a straggler never costs more than forcing it, working
capital and overhead make up the lock, more stragglers mean more overhead,
and the smallest starter channel is the smallest to 1,000 sat; and (round 3) that an own exit
counts the host's sweep, a stall its HTLC anchor, yearly shares 365 / 30 months, and that the
fee-weighted year's bands are #368's.
Standard library only; no network.
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "hostecon", "model.py")
DOC = os.path.join(ROOT, "docs", "design-2026-12", "HOST-ECONOMICS.md")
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
rows = [ln for ln in r.stdout.splitlines() if ln.startswith("|") and not ln.startswith("|---")]
doc = open(DOC, encoding="utf-8").read().splitlines()
missing = [ln for ln in rows if ln not in doc]
check(len(rows) > 50, f"the model printed {len(rows)} table rows")
check(not missing, "every model row is in HOST-ECONOMICS.md"
      + ("" if not missing else ": first missing " + missing[0]))


def model_tables(out):
    """The model's table rows by heading letter (## A. ... ## L.)."""
    tabs, cur = {}, None
    for ln in out.splitlines():
        if ln.startswith("## ") and ln[4:5] == ".":
            cur = ln[3]
            tabs[cur] = []
        elif cur and ln.startswith("|") and not ln.startswith("|---"):
            tabs[cur].append(ln)
    return tabs


def doc_tables(heading):
    """The table rows under one heading of the document, up to the next heading."""
    at = next(i for i, ln in enumerate(doc) if ln.startswith(heading))
    out = []
    for ln in doc[at + 1:]:
        if ln.startswith("#"):
            break
        if ln.startswith("|") and not ln.startswith("|---"):
            out.append(ln)
    return out


# Each section's tables are exactly the model's, in order, with no stale or extra row.
SECTIONS = {"A": "### 3.1 ", "B": "### 3.2 ", "C": "### 3.3 ", "D": "### 3.4 ", "E": "### 3.5 ",
            "F": "### 3.6 ", "G": "### 3.7 ", "J": "### 3.8 ", "K": "### 3.9 ", "H": "### 4.1 ",
            "I": "### 4.2 ", "L": "## 5. ", "M": "### 3.10 "}
tabs = model_tables(r.stdout)
check(sorted(tabs) == sorted(SECTIONS), f"the model prints tables {''.join(sorted(tabs))}")
for letter, heading in SECTIONS.items():
    got = doc_tables(heading)
    want = tabs.get(letter, [])
    check(got == want and want, f"section '{heading.strip()}' holds exactly the model's table {letter} "
          f"({len(want)} rows)" + ("" if got == want else f"; first difference at row "
          f"{next((i for i, (a, b) in enumerate(zip(got, want)) if a != b), min(len(got), len(want)))}"))

r = run("--one", "16", "5", "100000")
check(r.returncode == 0 and "LOCKED per member                        101,765 sat  $101.77" in r.stdout,
      "section 0's headline (16 members, 5 sat/vB, $100k) is 101,765 sat locked")
# Section 0's table: each row's sat and USD figures are the model's --one 16 5 100000 output.
one = {}
for ln in r.stdout.splitlines()[2:]:
    parts = ln.split()
    if len(parts) >= 3 and parts[-2] == "sat":
        one[" ".join(parts[:-3])] = (parts[-3], parts[-1])
sec0 = "\n".join(doc[doc.index("## 0. The answer in brief"):doc.index("## 1. The factory being costed")])
for label, row in (("WORKING CAPITAL (usable room)", "| Working capital"),
                   ("OVERHEAD LOCKED", "| Overhead locked"),
                   ("LOCKED per member", "| **Locked in all**"),
                   ("HOST OVERHEAD / month", "| Host overhead a month"),
                   ("MEMBER OVERHEAD / month", "| Member overhead a month"),
                   ("working capital cost / month at 5%", "| Working capital's own cost")):
    sat, dollars = one.get(label, ("?", "?"))
    line = next((x for x in sec0.splitlines() if x.startswith(row)), "")
    check(sat in line and dollars in line, f"section 0 row '{row[2:]}' shows {sat} sat and {dollars}")
# Section 0's shares and smallest channels are the model's.
for ln in r.stdout.splitlines():
    ln = ln.strip()
    if ln.startswith("host overhead, % of channel a year") or ln.startswith("member overhead, % of balance"):
        v = ln.split()[-1]
        check(v in sec0, f"section 0 shows the model's share {v}")
    if ln.startswith("host overhead, % of earnings"):
        v = ln.split("  ")[-1].strip()
        check(v in sec0, f"section 0 shows the model's earnings shares {v}")
    if ln.startswith("smallest channel, overhead"):
        host = ln.split("host ")[1].split(",")[0] + "," + ln.split("host ")[1].split(",")[1]
        member = ln.split("member ")[1].split(";")[0]
        check(host in sec0 and member in sec0, f"section 0 shows the smallest channels {host} and {member}")
    if ln.startswith("smallest channel whose earnings"):
        v = ln.split(": ")[1].split(" / ")[1]
        check(v in sec0, f"section 0 shows the 4% earnings line {v}")

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(TOOL))
import model  # noqa: E402

for n in (3, 4, 5, 8, 16, 23, 64):
    lo, hi = model.Factory(n, 2), model.Factory(n, 5)
    check(hi.lock_total() > lo.lock_total(), f"{n} members: the lock grows with R")
    for f in (1, 5, 20, 100, 500):
        fx = model.Factory(n, model.R_rule(f))
        prepaid_path = sum(model.fee(fx.R, model.node_vb(k)) + model.ANCHOR_TREE for k in fx.path_ks)
        check(fx.forced_exit(f) >= prepaid_path, f"{n} members at {f}: forcing costs at least the prepaid path")
        check(fx.stall(f) > fx.forced_exit(f), f"{n} members at {f}: a stall costs more than a plain forced exit")
        check(fx.straggler(f) <= fx.forced_exit(f), f"{n} members at {f}: a straggler costs at most forcing it")
        check(fx.straggler(f) >= fx.path_cost(f), f"{n} members at {f}: a straggler always costs its path")

for n in (4, 16, 64):
    for f in (1, 5, 20, 100):
        fx = model.Factory(n, model.R_rule(f))
        check(model.working_capital(fx) + model.overhead_locked(fx) == fx.lock_total(),
              f"{n} members at {f}: working capital and overhead make up the lock")
        lo = model.host_overhead(fx, f, 100_000, straggle=0.0)["total"]
        hi = model.host_overhead(fx, f, 100_000, straggle=0.05)["total"]
        check(hi > lo, f"{n} members at {f}: more stragglers, more host overhead")
        mins = [model.starter(n, f, 100_000, t) for t in model.THRESHOLDS]
        hs = [h or 10**9 for h, _ in mins]
        ms = [m or 10**9 for _, m in mins]
        check(hs == sorted(hs, reverse=True) and ms == sorted(ms, reverse=True),
              f"{n} members at {f}: a looser threshold never needs a larger channel")
        for t, (h, m) in zip(model.THRESHOLDS, mins):
            for who, c, share in (("host", h, model.host_pct), ("member", m, model.member_pct)):
                if c is not None and c > model.CHANNEL_MIN:
                    check(share(n, f, 100_000, c) <= t < share(n, f, 100_000, c - 1000),
                          f"{n} members at {f}: the {who}'s {t:.0%} channel is the smallest to 1,000 sat")

# Round 3 (review rev367): the host's sweep after an own exit, the stall's HTLC anchor, the 365-day
# year, and the fee-weighted year from #368's measured bands.
for n in (4, 16, 64):
    for f in (1, 5, 20, 100):
        fx = model.Factory(n, model.R_rule(f))
        prepaid = (sum(model.fee(fx.R, model.node_vb(k)) + model.ANCHOR_TREE for k in fx.path_ks)
                   + model.fee(fx.R, model.COMMIT_VB) + model.ANCHOR_MEMBER_CM)
        check(fx.own_exit(f) == prepaid + model.fee(max(f, 1), model.SWEEP_VB),
              f"{n} members at {f}: an own exit costs the host its prepaid path and its sweep")
        cvb = model.COMMIT_VB + model.HTLC_OUT_VB
        floor = (fx.path_cost(f) + model.fee(fx.R, cvb) + model.ANCHOR_HOST_CM
                 + model.fee(max(f, 1), model.SWEEP_VB) + model.ANCHOR_MEMBER_CM)
        check(fx.stall(f) >= floor, f"{n} members at {f}: a stall counts its HTLC transaction's anchor")
        o = model.host_overhead(fx, f, 100_000)["total"]
        check(abs(model.host_pct(n, f, 100_000, model.CHANNEL_SAT) - o * 365 / 30 / model.CHANNEL_SAT) < 1e-12,
              f"{n} members at {f}: the yearly share uses 365 / 30 months")
        check(model.host_overhead(fx, f, 100_000, sched=0.16)["total"] <= o,
              f"{n} members at {f}: scheduling never raises the overhead")
for name, years in model.FEE_PERIODS:
    b = model.band_shares(years)
    check(abs(sum(b) - 1) < 1e-9 and min(b) >= 0, f"{name}: the fee bands' shares sum to 1")
check(abs(1 - model.band_shares([2025])[0] - 0.076) < 1e-9, "2025's share above 5 sat/vB is #368's 7.6%")
lo = model.weighted_overhead(16, 100_000, range(2025, 2027), model.BAND_FLOOR)
mid = model.weighted_overhead(16, 100_000, range(2025, 2027), model.BAND_MID)
check(lo <= mid, "the band floors give at most the band middles")
check(model.fmt(mid) in sec0 and model.pct(model.YEAR_MONTHS * mid / model.CHANNEL_SAT) in sec0,
      f"section 0 shows the 2025-2026 fee-weighted overhead {model.fmt(mid)}")

r = run("--bogus")
check(r.returncode == 2, "an unknown option is refused")

if failures:
    print(f"{len(failures)} failure(s)")
    sys.exit(1)
print("all passed")
