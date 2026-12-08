#!/usr/bin/env python3
"""Test for tools/channel-ledger.py (docs/SLICE-2-PLAN.md, SL2-E5): the
off-chain ledger fails on one altered satoshi.

    python3 -I tests/tools/test_channel_ledger.py

The snapshot is built here by hand, as R2-1 would end: a host and two
members, each with a 100,000-sat channel (fee 300, two 240-sat anchors);
m1 pays m2 5,000 (host fee 1), m2 pays m1 3,000 (fee 1), a third payment
fails, and a third channel holds a payment still in flight.

  1. The snapshot balances (as a module and through the command line).
  2. Every amount in it that moves money (not a failed payment's amount or
     fee), moved one satoshi up and (where it can) one down,
     makes it fail; the command line exits 1 and names the check.
  3. One satoshi moved between two outputs of one view (the view still sums
     to its funding) fails C2 and C3; moved in both views alike, C3 alone.
  4. Two views at different commitment numbers are not compared (C2), but
     each still sums (C1).
  5. A payment not ended, and malformed snapshots (an unknown key, a
     negative or true amount, a channel twice, a view twice, a payment
     whose payer is its payee), are refused: exit 1 and 2.
Standard library only.
"""
import copy
import importlib.util
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(os.path.dirname(os.path.dirname(HERE)), "tools", "channel-ledger.py")
spec = importlib.util.spec_from_file_location("channel_ledger", TOOL)
ledger = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ledger)

failures = []


def ok(cond, what):
    print(("ok   " if cond else "FAIL ") + what, flush=True)
    if not cond:
        failures.append(what)


def view(party, n, host_sat, member, member_sat, extra=()):
    outs = [{"to": "host", "sat": host_sat}, {"to": member, "sat": member_sat}]
    outs += [{"to": to, "sat": s} for to, s in extra]
    outs += [{"to": "anchor", "sat": 240}, {"to": "anchor", "sat": 240}]
    return {"party": party, "commitment": n, "fee_sat": 300, "outputs": outs}


def channel(cid, member, host_sat, member_sat, n=7, extra=()):
    return {"id": cid, "funding_sat": 100000,
            "views": [view("host", n, host_sat, member, member_sat, extra),
                      view(member, n, host_sat, member, member_sat, extra)]}


def snapshot():
    """R2-1's end, by hand: 99,220 to split in each channel."""
    return {
        "channels": [channel("host-m1", "m1", 61221, 37999),
                     channel("host-m2", "m2", 87221, 11999),
                     channel("host-m3", "m3", 79219, 15000, n=3, extra=(("htlc:p9", 5001),))],
        "balances": {"host": 61221 + 87221 + 79219, "m1": 37999, "m2": 11999, "m3": 15000},
        "payments": [
            {"id": "p1", "state": "done", "amount_sat": 5000, "fee_sat": 1, "payer": "m1", "host": "host", "payee": "m2",
             "before": {"m1": 40000, "host": 148440, "m2": 10000},
             "after": {"m1": 34999, "host": 148441, "m2": 15000}},
            {"id": "p2", "state": "done", "amount_sat": 3000, "fee_sat": 1, "payer": "m2", "host": "host", "payee": "m1",
             "before": {"m2": 15000, "host": 148441, "m1": 34999},
             "after": {"m2": 11999, "host": 148442, "m1": 37999}},
            {"id": "p3", "state": "failed", "amount_sat": 2000, "fee_sat": 1, "payer": "m1", "host": "host", "payee": "m2",
             "before": {"m1": 37999, "host": 148442, "m2": 11999},
             "after": {"m1": 37999, "host": 148442, "m2": 11999}},
        ],
    }


def cli(state):
    fd, path = tempfile.mkstemp(suffix=".json")
    with os.fdopen(fd, "w") as f:
        json.dump(state, f)
    try:
        r = subprocess.run([sys.executable, "-I", TOOL, path], capture_output=True, text=True, timeout=60)
    finally:
        os.unlink(path)
    return r.returncode, r.stdout + r.stderr


def amounts(obj, path=()):
    """Every amount's path in the snapshot (not the commitment numbers)."""
    if isinstance(obj, dict):
        for k, v in obj.items():
            if k == "commitment":
                continue
            yield from amounts(v, path + (k,))
    elif isinstance(obj, list):
        for i, v in enumerate(obj):
            yield from amounts(v, path + (i,))
    elif isinstance(obj, int) and not isinstance(obj, bool):
        yield path


def setp(obj, path, fn):
    for k in path[:-1]:
        obj = obj[k]
    obj[path[-1]] = fn(obj[path[-1]])


def fails_of(state):
    try:
        return ledger.check(state)
    except ledger.Malformed as e:
        return ["malformed: %s" % e]


def main():
    base = snapshot()
    ok(ledger.check(base) == [], "1: the hand-built snapshot balances (module) %s" % ledger.check(base))
    code, out = cli(base)
    ok(code == 0 and "3 channel(s) and 3 payment(s) balance" in out, "1: the command line passes it (exit %s)" % code)

    # A failed payment's amount and fee move no one's balance: no ledger can see them change.
    paths = [p for p in amounts(base) if p not in (("payments", 2, "amount_sat"), ("payments", 2, "fee_sat"))]
    ok(len(paths) == 61, "2: the sweep sees every amount that moves money (%d)" % len(paths))
    missed = []
    for p in paths:
        for d in (1, -1):
            if d < 0 and _get(base, p) == 0:
                continue
            s = copy.deepcopy(base)
            setp(s, p, lambda v: v + d)
            if not fails_of(s):
                missed.append((p, d))
    ok(not missed, "2: every amount moved one satoshi up or down fails (%d cases; missed %s)" % (2 * len(paths), missed[:5]))
    s = copy.deepcopy(base)
    s["payments"][0]["after"]["host"] += 1
    code, out = cli(s)
    ok(code == 1 and "FAIL P1 p1 (done): host moved +2, should move +1" in out,
       "2: the command line exits 1 and names the check (exit %s)" % code)
    s = copy.deepcopy(base)
    s["channels"][1]["views"][0]["outputs"][0]["sat"] -= 1
    code, out = cli(s)
    ok(code == 1 and "FAIL C1 host-m2, host's commitment 7" in out and "FAIL C2 host-m2" in out
       and "FAIL C3 host" in out, "2: one satoshi short in the host's view: C1, C2, C3 (exit %s)" % code)

    s = copy.deepcopy(base)
    outs = s["channels"][0]["views"][1]["outputs"]   # m1's view
    outs[0]["sat"] -= 1
    outs[1]["sat"] += 1
    f = fails_of(s)
    ok(any(x.startswith("C2 host-m1") for x in f) and any(x.startswith("C3 m1") for x in f)
       and not any(x.startswith("C1") for x in f), "3: one satoshi moved within m1's view: C2 and C3, not C1 %s" % f)
    for v in s["channels"][0]["views"]:
        v["outputs"][0]["sat"], v["outputs"][1]["sat"] = 61220, 38000
    f = fails_of(s)
    ok(sorted(x.split()[0] + " " + x.split()[1] for x in f) == ["C3 host:", "C3 m1:"],
       "3: moved in both views alike: C3 for both parties, nothing else %s" % f)

    s = copy.deepcopy(base)
    v = s["channels"][0]["views"][1]
    v["commitment"] = 8
    v["outputs"][0]["sat"] -= 1000
    v["outputs"][1]["sat"] += 1000
    s["balances"]["m1"] += 1000
    ok(fails_of(s) == [], "4: views at commitments 7 and 8 differ and are not compared %s" % fails_of(s))
    v["outputs"][1]["sat"] += 1
    s["balances"]["m1"] += 1
    ok([x.split(",")[0] for x in fails_of(s)] == ["C1 host-m1"], "4: but each still sums to the funding %s" % fails_of(s))

    s = copy.deepcopy(base)
    s["payments"][2]["state"] = "pending"
    code, out = cli(s)
    ok(code == 1 and "P1 p3: state 'pending', not done or failed" in out, "5: a payment not ended fails (exit %s)" % code)
    bad = []
    for name, fn in (
            ("an unknown key", lambda s: s["channels"][0].update(extra=1)),
            ("a negative amount", lambda s: s["channels"][0]["views"][0]["outputs"][0].update(sat=-1)),
            ("a true amount", lambda s: s["payments"][0].update(fee_sat=True)),
            ("a channel twice", lambda s: s["channels"].append(copy.deepcopy(s["channels"][0]))),
            ("a view twice", lambda s: s["channels"][0]["views"].append(copy.deepcopy(s["channels"][0]["views"][0]))),
            ("payer as payee", lambda s: s["payments"][0].update(payee="m1")),
            ("a missing party", lambda s: s["payments"][0]["after"].pop("m2")),
            ("a balance with no view", lambda s: s["balances"].update(m9=0))):
        s = copy.deepcopy(base)
        fn(s)
        code, out = cli(s)
        if code != 2 or "cannot read the snapshot" not in out:
            bad.append((name, code))
    ok(not bad, "5: malformed snapshots exit 2 %s" % bad)

    if failures:
        print("FAIL: %d check(s)" % len(failures))
        return 1
    print("PASS: channel_ledger")
    return 0


def _get(obj, path):
    for k in path:
        obj = obj[k]
    return obj


if __name__ == "__main__":
    sys.exit(main())
