#!/usr/bin/env python3
"""Test for tools/hostecon/model.py, the host economics model.

    python3 -I tests/tools/test_hostecon.py

Runs the model's self-checks (the solo tree's funding against SOLO-A and
SOLO-RT, P(R), the path sizes), then checks that every table row the model
prints appears verbatim in docs/design-2026-12/HOST-ECONOMICS.md, so the
document cannot drift from its model. Also checks a few properties a change
to the model must keep: the lock grows with R, forcing never costs less than
the prepaid path, and a straggler never costs more than the failure at E.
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

r = run("--one", "16", "5", "100000")
check(r.returncode == 0 and "LOCKED per member                     101,765 sat  $101.77" in r.stdout,
      "section 0's headline (16 members, 5 sat/vB, $100k) is 101,765 sat locked")
# Section 0's table: each row's sat and USD figures are the model's --one 16 5 100000 output.
one = {}
for ln in r.stdout.splitlines()[2:]:
    parts = ln.split()
    if len(parts) >= 3 and parts[-2] == "sat":
        one[" ".join(parts[:-3])] = (parts[-3], parts[-1])
sec0 = "\n".join(doc[doc.index("## 0. The answer in brief"):doc.index("## 1. The factory being costed")])
for label, row in (("receiving room (locked)", "| Receiving room"), ("P(R) (locked)", "| Payout reserve P(R)"),
                   ("tree fees + anchors (locked)", "| Prepaid tree fees"), ("LOCKED per member", "| **Locked in all**"),
                   ("rotation share per life (spent)", "| The day's renewal"),
                   ("forced exit (spent, per event)", "| One straggler forced out"),
                   ("own exit (spent, per event)", "| One member leaving alone")):
    sat, dollars = one.get(label, ("?", "?"))
    line = next((x for x in sec0.splitlines() if x.startswith(row)), "")
    check(sat in line and dollars in line, f"section 0 row '{row[2:]}' shows {sat} sat and {dollars}")
b5, b10 = one["break-even / month at 5%"], one["break-even / month at 10%"]
line = next((x for x in sec0.splitlines() if x.startswith("| **Break-even")), "")
check(all(v in line for v in (b5[0], b10[0], b5[1], b10[1])), f"section 0's break-even shows {b5[0]} and {b10[0]} sat")

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(TOOL))
import model  # noqa: E402

for n in (3, 4, 5, 8, 16, 23, 64):
    lo, hi = model.Factory(n, 2), model.Factory(n, 5)
    check(hi.lock_total() > lo.lock_total(), f"{n} members: the lock grows with R")
    for f in (1, 5, 20, 100, 500):
        fx = model.Factory(n, model.R_rule(f))
        check(fx.forced_exit(f) >= fx.own_exit() - model.ANCHOR_MEMBER_CM,
              f"{n} members at {f}: forcing costs at least the prepaid path")
        check(fx.straggler(f) <= fx.forced_exit(f), f"{n} members at {f}: a straggler costs at most forcing it")
        check(fx.straggler(f) >= fx.path_cost(f), f"{n} members at {f}: a straggler always costs its path")

r = run("--bogus")
check(r.returncode == 2, "an unknown option is refused")

if failures:
    print(f"{len(failures)} failure(s)")
    sys.exit(1)
print("all passed")
