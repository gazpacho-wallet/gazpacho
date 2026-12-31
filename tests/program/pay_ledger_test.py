#!/usr/bin/env python3
"""program_pay_ledger: the stage 1 run's expected ledger (pay_ledger.py) against made-up programs and a made-up chain,
each planted error of which must make it fail. No program and no node runs.

    python3 -I pay_ledger_test.py WORK_DIR

The programs here (Fake) do the run's own payments with their own arithmetic and answer as the real ones do: balances,
commitments, journals. The chain is a recorded set of answers read by the real tools/chain-ledger.py, through the run's
own call of it (solo_factory_regtest.ledger).
"""
import copy
import json
import os
import sys
from types import SimpleNamespace

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pay_ledger as L  # noqa: E402
import pay_steps as P  # noqa: E402
import solo_factory_regtest as S  # noqa: E402
from gzp_harness import Checks  # noqa: E402
from regtest_kit import ser_tx  # noqa: E402

check = Checks()
NAMES = [n for n, _ in P.FIRST]
BASE, PPM = 1000, 1000            # the terms the run writes (terms.md T2)
SCRIPT = {n: "5120" + "%02x" % (0xa1 + i) * 32 for i, n in enumerate(NAMES)}
HOST_SCRIPT = {n: "5120" + "%02x" % (0xc1 + i) * 32 for i, n in enumerate(NAMES)}
STRANGER, CHANGE = "5120" + "ee" * 32, "5120" + "dd" * 32


def txid(raw):
    return L.CL.parse_tx(bytes.fromhex(raw))["txid"]


COIN = ser_tx(2, [("77" * 32, 0, 0xfffffffd)], [(S.COIN_SAT, CHANGE)])
FUND = ser_tx(2, [(txid(COIN), 0, 0xfffffffd)], [(S.FUNDING_SAT, "5120" + "f0" * 32), (S.COIN_SAT - S.FUNDING_SAT - 16, CHANGE)])
NODE_SAT = 2 * S.CAPACITY + S.ANCHOR_SAT + S.TREE_TX_FEE
ROOT = ser_tx(3, [(txid(FUND), 0, 1)], [(S.CAPACITY, "5120" + "f1" * 32), (NODE_SAT, "5120" + "f2" * 32), (S.ANCHOR_SAT, L.P2A)])
NODE = ser_tx(3, [(txid(ROOT), 1, 1)], [(S.CAPACITY, "5120" + "f3" * 32), (S.CAPACITY, "5120" + "f4" * 32), (S.ANCHOR_SAT, L.P2A)])
PLACE = {"m1": (txid(ROOT), 0), "m2": (txid(NODE), 0), "m3": (txid(NODE), 1)}


class Fake:
    """The four programs: they move the money themselves, by what they were told, and never read the ledger."""

    def __init__(self):
        self.b = {n: 0 for n in NAMES}
        self.pays = {w: {} for w in ["host"] + NAMES}

    def move(self, payer, payee, sat, ref, fee=None, times=1):
        fee = (BASE + sat + 999) // 1000 if fee is None else fee     # 1,000 ppm of sat, in msat, is sat
        for _ in range(times):
            if payer != "host":
                self.b[payer] -= sat + fee
            self.b[payee] += sat
        self.pays[payer][ref] = "done"

    def raw(self, n, off=0, fee=None):
        b = self.b[n]
        fee = (17 if b else 13) if fee is None else fee
        outs = [(S.CAPACITY - 240 - fee - b - off, HOST_SCRIPT[n])] + ([(b + off, SCRIPT[n])] if b else []) + [(240, L.P2A)]
        return ser_tx(3, [(*PLACE[n], 1)], outs)

    def view(self):
        raw = {n: self.raw(n) for n in NAMES}
        return L.View({n: (b, b) for n, b in self.b.items()}, {n: (b, b) for n, b in self.b.items()},
                      {n: ((txid(raw[n]),) * 2, ("m" + n,) * 2) for n in NAMES}, raw, copy.deepcopy(self.pays))


def book():
    k = L.Book(NAMES, S.CAPACITY, BASE, PPM)
    k.scripts, k.funding = dict(SCRIPT), dict(PLACE)
    return k


def run(**plant):
    """The run's payments given to a Book and to a Fake; `plant`: {index of a payment: how the Fake does it wrong}."""
    k, f = book(), Fake()
    pays = [("host", n, sat) for n, sat in P.FIRST] + [x[:3] for x in P.PLAIN + P.KILLED] + [P.LAST]
    for i, (a, b, sat) in enumerate(pays):
        ref = "%016x" % i
        k.host_paid(b, sat, ref) if a == "host" else k.paid(a, b, sat, ref)
        f.move(a, b, sat, ref, **plant.get("p%d" % i, {}))
    return k, f


def altered(v):
    """(what, a copy of view v with one thing wrong): used on the programs' own view by the rehearsal too."""
    for name in ("live", "journal"):
        for n in getattr(v, name):
            for end in (0, 1):
                for d in (1, -1):
                    w = copy.deepcopy(v)
                    t = list(getattr(w, name)[n])
                    t[end] += d
                    getattr(w, name)[n] = tuple(t)
                    yield "%s %+d sat at %s, %s" % (name, d, "the host's end" if end else "the member's end", n), w
    for n in v.live:
        for i in (0, 1):
            w = copy.deepcopy(v)
            t = list(w.txids[n])
            t[i] = (t[i][0], "00" * 32)
            w.txids[n] = tuple(t)
            yield "two ends that name different commitments, %s" % n, w
        w = copy.deepcopy(v)
        t = L.CL.parse_tx(bytes.fromhex(w.raw[n]))
        outs = [(o["value"], o["script"]) for o in t["outputs"]]
        outs[0] = (outs[0][0] - 1, outs[0][1])
        w.raw[n] = ser_tx(t["version"], [(i["prev_txid"], i["prev_vout"], i["sequence"]) for i in t["inputs"]], outs, t["locktime"])
        w.txids[n] = ((txid(w.raw[n]),) * 2, w.txids[n][1])
        yield "a satoshi less in an output of the host's commitment, %s" % n, w
        w = copy.deepcopy(v)
        w.raw[n] = None
        yield "no commitment logged, %s" % n, w
        w = copy.deepcopy(v)
        w.live[n] = (None, w.live[n][1])
        yield "a member that does not answer, %s" % n, w
    for who in v.paid:
        w = copy.deepcopy(v)
        w.paid[who]["ff" * 8] = "done"
        yield "a payment nobody ordered in the journal of %s" % who, w
        for ref in list(v.paid[who])[:1]:
            for st in ("pending", "failed"):
                w = copy.deepcopy(v)
                w.paid[who][ref] = st
                yield "a payment %s in the journal of %s" % (st, who), w


def chain(k, f, work, label, commits=None, extra=(), groups=None):
    """The end of run 1 on a made-up chain, read by tools/chain-ledger.py: (it passed, what it said)."""
    raws = {n: f.raw(n) for n in NAMES}
    on = commits or raws
    paths = {"/blocks/tip/height": "900"}
    txs = [(COIN, 700), (FUND, 710), (ROOT, 850), (NODE, 852)] + [(on[n], 860) for n in NAMES] + list(extra)
    for raw, h in txs:
        t = L.CL.parse_tx(bytes.fromhex(raw))
        paths["/tx/%s/hex" % t["txid"]] = raw
        paths["/tx/%s/status" % t["txid"]] = json.dumps({"confirmed": True, "block_height": h, "block_hash": "%064x" % h})
        for i in range(len(t["outputs"])):
            paths.setdefault("/tx/%s/outspend/%d" % (t["txid"], i), json.dumps({"spent": False}))
        for i, x in enumerate(t["inputs"]):
            paths["/tx/%s/outspend/%d" % (x["prev_txid"], x["prev_vout"])] = json.dumps(
                {"spent": True, "txid": t["txid"], "vin": i, "status": {"confirmed": True, "block_height": h, "block_hash": "%064x" % h}})
    fixture = os.path.join(work, label + ".json")
    with open(fixture, "w") as out:
        json.dump({"paths": {p: {"status": 200, "body": b} for p, b in paths.items()}}, out)
    g, expect = k.chain_forced(raws, S.TREE_TXS, S.TREE_TX_FEE)
    g = [x for x in g if groups is None or x[0] in groups]
    expect = [x for x in expect if groups is None or x[0] in groups or x[0] in ("anchor", "fees")]
    r = SimpleNamespace(rt=SimpleNamespace(url="fixture:" + fixture), funding=txid(FUND),
                        change=(CHANGE, S.COIN_SAT - S.FUNDING_SAT - 16), fund_fee=16, w=SimpleNamespace(work=work))
    return S.ledger(r, label, g, expect)


def main():
    work = os.path.abspath(sys.argv[1])
    os.makedirs(work, exist_ok=True)
    k, f = run()
    check(k.problems(f.view()) == [], "the run's payments, done right, agree (%s)" % k.problems(f.view()))
    check(k.bal == {"m1": 6619, "m2": 2309, "m3": 6042} and k.given == 15000 and k.earned == 30,
          "worked by hand: 6,619, 2,309 and 6,042; the host gave 15,000 and earned 30 (%s, %d, %d)" % (k.bal, k.given, k.earned))
    check([k.cost(s) for s in (21, 2300, 1000, 999)] == [23, 2304, 1002, 1001] and k.just_over(2309) == 2306,
          "worked by hand: the fee is 1,000 msat and 0.1 %, rounded up to the satoshi")

    # the planted errors, in what the programs do; m1's payment of 2,300 is payment 3
    for what, plant in (("a payment sent twice", {"times": 2}), ("a missing fee", {"fee": 0}), ("a fee one satoshi short", {"fee": 3}),
                        ("a fee one satoshi over", {"fee": 5})):
        k2, f2 = run(p3=plant)
        check(k2.problems(f2.view()), "planted, %s: refused (%s)" % (what, k2.problems(f2.view())[:1]))
    k2, f2 = run(p1={"times": 2})
    check(k2.problems(f2.view()), "planted, the host's own payment sent twice: refused")
    # in the ledger itself
    try:
        k.paid("m1", "m2", 2300, "%016x" % 3)
        twice = False
    except L.Twice:
        twice = True
    check(twice and k.problems(f.view()) == [], "planted, one payment counted twice under its own hash: the ledger refuses it")
    k2, f2 = run()
    k2.paid("m1", "m2", 2300, "another")
    check(k2.problems(f2.view()), "planted, one payment counted twice under two hashes: refused")
    k2, f2 = run()
    k2.failed("m1", "m2", 2300, "back")
    check(k2.problems(f2.view()), "planted, a payment the payer has no record of: refused")
    # one satoshi off, anywhere
    n = 0
    for what, w in altered(f.view()):
        n += 1
        check(k.problems(w), "planted, %s: refused" % what)
    check(n >= 40, "%d alterations tried" % n)
    v = f.view()
    v.live = {m: (b[0], None) for m, b in v.live.items()}
    v.txids = {m: ((None, t[0][1]), (t[1][0], None)) for m, t in v.txids.items()}
    check(k.problems(v), "a host that does not answer is refused")
    v.gone = {"host"}
    check(k.problems(v) == [], "and passed over once the test itself stopped it for good")
    v.journal["m1"] = (6619, 6620)
    check(k.problems(v), "its journal is still compared")
    v = f.view()
    v.raw["m1"] = f.raw("m1").replace(SCRIPT["m1"], STRANGER)
    v.txids["m1"] = ((txid(v.raw["m1"]),) * 2, v.txids["m1"][1])
    check(k.problems(v), "planted, the member's output paid to another script: refused")
    v = f.view()
    v.raw["m2"] = f.raw("m2").replace(L.flip(PLACE["m2"][0]) + "00000000", L.flip(PLACE["m3"][0]) + "01000000")
    v.txids["m2"] = ((txid(v.raw["m2"]),) * 2, v.txids["m2"][1])
    check(any("channel output" in p for p in k.problems(v)), "planted, m2's commitment over m3's output: refused")

    # the chain at the end
    for fee, right in ((16, True), (15, False), (33, False)):
        said = []
        r = SimpleNamespace(ok=lambda c, _: said.append(bool(c)))
        S.funded(r, {"vsize": 153, "vout": [{"scriptPubKey": {"hex": "51"}, "value": S.FUNDING_SAT / 1e8},
                                            {"scriptPubKey": {"hex": CHANGE}, "value": (S.COIN_SAT - S.FUNDING_SAT - fee) / 1e8}]})
        check(all(said) == right and r.fund_fee == fee, "a funding of 153 vB that pays %d sat is %s" % (fee, "taken" if right else "refused"))
    ok, err = chain(k, f, work, "right")
    check(ok, "the chain, ended right, agrees to the satoshi (%s)" % err)
    _, expect = k.chain_forced({m: f.raw(m) for m in NAMES}, S.TREE_TXS, S.TREE_TX_FEE)
    check(sum(x for _, x in expect) == S.FUNDING_SAT and dict(expect)["fees"] == 85 and dict(expect)["anchor"] == 1200,
          "%d = the members, the host, 5 anchors and 85 of fees" % S.FUNDING_SAT)
    plain = {m: f.raw(m) for m in NAMES}
    for what, commits, words in (
            ("one satoshi moved from the host to m1", {**plain, "m1": f.raw("m1", off=1)}, "m1 is 6620"),
            ("a commitment that pays a satoshi less fee", {**plain, "m3": f.raw("m3", fee=16)}, "fees is 100, expected 101"),
            ("m2's older state", {**plain, "m2": run(p10={"times": 0})[1].raw("m2")}, "m2 is 4613")):
        ok, err = chain(k, f, work, "planted", commits)
        check(not ok and words in err, "planted on the chain, %s: refused (%s)" % (what, err[-120:]))
    ok, err = chain(k, f, work, "nogroup", {**plain, "m1": f.raw("m1").replace(SCRIPT["m1"], STRANGER)})
    check(not ok and "in no group" in err, "planted on the chain, an output in no group: refused (%s)" % err[:120])
    ok, err = chain(k, f, work, "unnamed", groups=["m1", "m2", "host-m1", "host-m2", "host-m3"])
    check(not ok and "in no group" in err, "planted in the groups, m3 left out: refused")
    theft = ser_tx(2, [(txid(plain["m1"]), 1, 0)], [(6000, STRANGER)])
    ok, err = chain(k, f, work, "theft", extra=[(theft, 870)])
    check(not ok and "in no group" in err, "planted on the chain, m1's output taken by a stranger: refused")
    return check.result("program_pay_ledger", work)


if __name__ == "__main__":
    sys.exit(main())
