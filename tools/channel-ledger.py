#!/usr/bin/env python3
"""The off-chain ledger: channels and payments add up, from what each party reports.

docs/SLICE-2-PLAN.md, piece SL2-E5, beside P1's on-chain tools/chain-ledger.py
(which counts what confirmed transactions moved). This tool links to no
Gazpacho code and reads one JSON file, a snapshot the test harness
(tests/program/slice2.py) builds from every party's own reports:

    python3 -I tools/channel-ledger.py STATE.json

    {
      "channels": [
        {"id": "host-m1", "funding_sat": 100000,
         "views": [
           {"party": "host", "commitment": 3, "fee_sat": 300,
            "outputs": [{"to": "host", "sat": 49459}, {"to": "m1", "sat": 45000},
                        {"to": "htlc:p2", "sat": 5001}, {"to": "anchor", "sat": 240}]},
           {"party": "m1", "commitment": 3, "fee_sat": 300, "outputs": [...]}
         ]}
      ],
      "balances": {"host": 149459, "m1": 45000},
      "payments": [
        {"id": "p1", "state": "done", "amount_sat": 5000, "fee_sat": 1,
         "payer": "m1", "host": "host", "payee": "m2",
         "before": {"m1": 50000, "host": 100000, "m2": 0},
         "after": {"m1": 44999, "host": 100001, "m2": 5000}}
      ]
    }

A view is one party's latest commitment of a channel: its outputs, each to a
party, to "htlc:PAYMENT", to "anchor", or to any other name the harness
gives, and the commitment's fee. The checks:

  C1  every view's outputs and fee sum to the channel's funding output;
  C2  two views of one channel at the same commitment number agree: the same
      total to each name and the same fee;
  C3  with "balances": a party's balance is the sum of the outputs to it in
      its own views (every channel it reported);
  P1  every payment's three balance changes agree: "done", the payer
      -(amount + fee), the host +fee, the payee +amount; "failed", none of
      the three moved. Any other state is refused (the check runs once every
      payment has ended).

Every amount is a whole number of satoshis from 0 to 21,000,000 coins; an
unknown key, a missing key, a duplicate channel or view is refused.

Exit codes: 0 every check passed; 1 a check failed (each printed); 2 usage or
a snapshot that cannot be read. Standard library only. As a module (loaded by
path), check(state) returns the list of failures and raises Malformed.
"""
import json
import sys

MAX_MONEY = 21000000 * 100000000


class Malformed(Exception):
    """The snapshot is not one this tool reads (exit 2)."""


def _keys(obj, where, required, optional=()):
    if not isinstance(obj, dict):
        raise Malformed("%s: not an object" % where)
    missing = [k for k in required if k not in obj]
    extra = [k for k in obj if k not in required and k not in optional]
    if missing or extra:
        raise Malformed("%s: missing %s, unknown %s" % (where, missing, extra))


def _sat(v, where):
    if isinstance(v, bool) or not isinstance(v, int) or v < 0 or v > MAX_MONEY:
        raise Malformed("%s: not an amount: %r" % (where, v))
    return v


def _name(v, where):
    if not isinstance(v, str) or not v or len(v) > 64:
        raise Malformed("%s: not a name: %r" % (where, v))
    return v


def check(state):
    """The failures (strings) of the snapshot `state`; [] if it balances."""
    fails = []
    _keys(state, "snapshot", ("channels",), ("balances", "payments"))
    if not isinstance(state["channels"], list):
        raise Malformed("channels: not a list")
    owned = {}            # party -> sat in its own views
    reported = set()      # parties with at least one view
    ids = set()
    for ci, ch in enumerate(state["channels"]):
        w = "channel %d" % ci
        _keys(ch, w, ("id", "funding_sat", "views"))
        cid = _name(ch["id"], w + " id")
        if cid in ids:
            raise Malformed("channel %s twice" % cid)
        ids.add(cid)
        funding = _sat(ch["funding_sat"], cid + " funding_sat")
        if funding == 0:
            raise Malformed("%s: funding_sat 0" % cid)
        if not isinstance(ch["views"], list) or not ch["views"]:
            raise Malformed("%s: no views" % cid)
        by_number = {}
        seen = set()
        for vi, v in enumerate(ch["views"]):
            vw = "%s view %d" % (cid, vi)
            _keys(v, vw, ("party", "commitment", "fee_sat", "outputs"))
            party = _name(v["party"], vw + " party")
            n = v["commitment"]
            if isinstance(n, bool) or not isinstance(n, int) or n < 0 or n >= 1 << 48:
                raise Malformed("%s: commitment %r" % (vw, n))
            if party in seen:
                raise Malformed("%s: %s gave two views" % (cid, party))
            seen.add(party)
            fee = _sat(v["fee_sat"], vw + " fee_sat")
            if not isinstance(v["outputs"], list):
                raise Malformed("%s: outputs not a list" % vw)
            totals = {}
            for oi, o in enumerate(v["outputs"]):
                ow = "%s output %d" % (vw, oi)
                _keys(o, ow, ("to", "sat"))
                to = _name(o["to"], ow + " to")
                totals[to] = totals.get(to, 0) + _sat(o["sat"], ow + " sat")
            total = sum(totals.values()) + fee
            if total != funding:
                fails.append("C1 %s, %s's commitment %d: outputs %d + fee %d = %d, not the funding %d"
                             % (cid, party, n, total - fee, fee, total, funding))
            reported.add(party)
            owned[party] = owned.get(party, 0) + totals.get(party, 0)
            by_number.setdefault(n, []).append((party, totals, fee))
        for n, vs in sorted(by_number.items()):
            p0, t0, f0 = vs[0]
            for p, t, f in vs[1:]:
                if t != t0 or f != f0:
                    diff = sorted(k for k in set(t) | set(t0) if t.get(k, 0) != t0.get(k, 0))
                    fails.append("C2 %s, commitment %d: %s and %s disagree (%s%s)"
                                 % (cid, n, p0, p, ", ".join("%s %d/%d" % (k, t0.get(k, 0), t.get(k, 0)) for k in diff),
                                    "" if f == f0 else "; fee %d/%d" % (f0, f)))
    if "balances" in state:
        b = state["balances"]
        if not isinstance(b, dict):
            raise Malformed("balances: not an object")
        for party, sat in sorted(b.items()):
            _name(party, "balances")
            _sat(sat, "balances " + party)
            if party not in reported:
                raise Malformed("balances: %s reported no channel" % party)
            if owned[party] != sat:
                fails.append("C3 %s: balance %d, but its own views give it %d" % (party, sat, owned[party]))
    pids = set()
    payments = state.get("payments", [])
    if not isinstance(payments, list):
        raise Malformed("payments: not a list")
    for pi, p in enumerate(payments):
        w = "payment %d" % pi
        _keys(p, w, ("id", "state", "amount_sat", "fee_sat", "payer", "host", "payee", "before", "after"))
        pid = _name(p["id"], w + " id")
        if pid in pids:
            raise Malformed("payment %s twice" % pid)
        pids.add(pid)
        amount, fee = _sat(p["amount_sat"], pid + " amount_sat"), _sat(p["fee_sat"], pid + " fee_sat")
        if amount == 0:
            raise Malformed("%s: amount_sat 0" % pid)
        roles = [_name(p[r], "%s %s" % (pid, r)) for r in ("payer", "host", "payee")]
        if len(set(roles)) != 3:
            raise Malformed("%s: payer, host and payee are not three parties" % pid)
        for side in ("before", "after"):
            _keys(p[side], "%s %s" % (pid, side), roles)
            for r in roles:
                _sat(p[side][r], "%s %s %s" % (pid, side, r))
        delta = {r: p["after"][r] - p["before"][r] for r in roles}
        payer, host, payee = roles
        if p["state"] == "done":
            want = {payer: -(amount + fee), host: fee, payee: amount}
        elif p["state"] == "failed":
            want = {payer: 0, host: 0, payee: 0}
        else:
            fails.append("P1 %s: state %r, not done or failed" % (pid, p["state"]))
            continue
        for r in roles:
            if delta[r] != want[r]:
                fails.append("P1 %s (%s): %s moved %+d, should move %+d" % (pid, p["state"], r, delta[r], want[r]))
    return fails


def main(argv):
    if len(argv) != 2:
        print("usage: channel-ledger.py STATE.json", file=sys.stderr)
        return 2
    try:
        with open(argv[1]) as f:
            state = json.load(f)
        fails = check(state)
    except (OSError, ValueError, Malformed) as e:
        print("channel-ledger: cannot read the snapshot: %s" % e, file=sys.stderr)
        return 2
    for f in fails:
        print("FAIL " + f)
    n_ch = len(state["channels"])
    n_p = len(state.get("payments", []))
    if fails:
        print("channel-ledger: %d check(s) failed over %d channel(s) and %d payment(s)" % (len(fails), n_ch, n_p))
        return 1
    print("channel-ledger: ok, %d channel(s) and %d payment(s) balance" % (n_ch, n_p))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
