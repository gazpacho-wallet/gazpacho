#!/usr/bin/env python3
"""program_pay_ledger: the stage 1 run's expected ledger (pay_ledger.py) against made-up programs and a made-up chain,
each planted error of which must make it fail. No program and no node runs.

    python3 -I pay_ledger_test.py WORK_DIR

The programs here (Fake) do the run's own payments with their own arithmetic and answer as the real ones do: balances,
commitments, journals; a commitment in a journal is a saved state of the engine, built and read by the run's own code
(own_commit.py). The chain is a recorded set of answers read by the real tools/chain-ledger.py, through the run's own
call of it (solo_factory_regtest.ledger) and its own reading of the answer (pay_ledger.Book.chain_end).
"""
import copy
import functools
import hashlib
import json
import os
import sys
from types import SimpleNamespace

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import own_commit as OC  # noqa: E402
import pay_ledger as L  # noqa: E402
import pay_steps as P  # noqa: E402
import pay_wallet as PW  # noqa: E402
import solo_factory_regtest as S  # noqa: E402
from gzp_harness import Checks  # noqa: E402
from regtest_kit import ser_tx  # noqa: E402

check = Checks()
NAMES = [n for n, _ in P.FIRST]
BASE, PPM = 1000, 1000            # the terms the run writes (terms.md T2)


@functools.lru_cache(maxsize=None)
def point(name):
    """A public key nobody holds the secret of, the same for the same name."""
    return PW.KR.ser33(PW.KR.mul(int.from_bytes(hashlib.sha256(name.encode()).digest(), "big")))


# the key each channel pays its member at: one of the member's own words' (pay_wallet.py), index 3
MEMBER_K = {n: b"\x02" + PW.KR.bip86(PW.KR.bip39_seed(PW.WORDS[n][1]), "regtest", 0, 3)[0] for n in NAMES}
SCRIPT = {n: PW.scripts(n)[3] for n in NAMES}
HOST_SCRIPT = {n: "5120" + "%02x" % (0xc1 + i) * 32 for i, n in enumerate(NAMES)}
STRANGER, CHANGE = "5120" + "ee" * 32, PW.scripts("host", 1)[1]


def txid(raw):
    return L.CL.parse_tx(bytes.fromhex(raw))["txid"]


COIN = ser_tx(2, [("77" * 32, 0, 0xfffffffd)], [(S.COIN_SAT, CHANGE)])
FUND = ser_tx(2, [(txid(COIN), 0, 0xfffffffd)], [(S.FUNDING_SAT, "5120" + "f0" * 32), (S.COIN_SAT - S.FUNDING_SAT - 16, CHANGE)])
NODE_SAT = 2 * S.CAPACITY + S.ANCHOR_SAT + S.TREE_TX_FEE
ROOT = ser_tx(3, [(txid(FUND), 0, 1)], [(S.CAPACITY, "5120" + "f1" * 32), (NODE_SAT, "5120" + "f2" * 32), (S.ANCHOR_SAT, L.P2A)])
NODE = ser_tx(3, [(txid(ROOT), 1, 1)], [(S.CAPACITY, "5120" + "f3" * 32), (S.CAPACITY, "5120" + "f4" * 32), (S.ANCHOR_SAT, L.P2A)])
PLACE = {"m1": (txid(ROOT), 0), "m2": (txid(NODE), 0), "m3": (txid(NODE), 1)}


def saved(n, balance, pending=0, stranger=False):
    """The engine's state of n's channel, as both journals hold it; the member's own key a stranger's when asked."""
    s = OC.State(funding_vout=PLACE[n][1], funding_amount=S.CAPACITY, payout_reserve=0, W=144, W_host=144, commit_feerate=100,
                 penalty_rate=1000, member_balance=balance, n_htlcs=pending)
    fields = [("funding_txid", bytes.fromhex(L.flip(PLACE[n][0])))] + [(k, point(n + k)) for k in ("pcp_host", "pcp_member")] + \
        [("member_K", MEMBER_K[n])]
    for k, v in fields:
        getattr(s, k)[:] = v
    for who in ("host", "member"):
        for k, _ in OC.Keys._fields_:
            getattr(getattr(s, who), k)[:] = point(("stranger" if stranger and (who, k) == ("member", "delayed") else n) + who + k)
    return s


def own(n, side, balance, **how):
    return OC.Own(saved(n, balance, **how), side, True, bytes(64))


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
        both = {n: (own(n, OC.MEMBER, b), own(n, OC.HOST, b)) for n, b in self.b.items()}
        raw = {n: x[1].hex for n, x in both.items()}
        return L.View({n: (b, b) for n, b in self.b.items()}, {n: (b, b) for n, b in self.b.items()},
                      {n: ((txid(raw[n]),) * 2, (x[0].txid,) * 2) for n, x in both.items()}, raw, both, copy.deepcopy(self.pays))


def book():
    k = L.Book(NAMES, S.CAPACITY, BASE, PPM)
    k.scripts, k.funding = dict(SCRIPT), dict(PLACE)
    k.keys = {n: OC.keys(saved(n, 0)) for n in NAMES}
    return k


def run(**plant):
    """The run's payments given to a Book and to a Fake; `plant`: {index of a payment: how the Fake does it wrong}."""
    k, f = book(), Fake()
    pays = [("host", n, sat) for n, sat in (P.DUSTY,) + P.FIRST] + [x[:3] for x in P.PLAIN + P.KILLED] + [P.LAST]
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
        t = L.CL.parse_tx(bytes.fromhex(w.raw[n]))
        w.raw[n] = ser_tx(3, [(t["inputs"][0]["prev_txid"], t["inputs"][0]["prev_vout"], 1)], [(o["value"], o["script"]) for o in t["outputs"]], 500)
        w.txids[n] = ((txid(w.raw[n]),) * 2, w.txids[n][1])
        yield "a lock time on the host's commitment, %s" % n, w
        for end in (0, 1):
            w = copy.deepcopy(v)
            w.own[n][end].pending = 1
            yield "a payment pending on %s own commitment alone, %s" % ("the host's" if end else "the member's", n), w
            w = copy.deepcopy(v)
            w.own[n] = tuple(None if i == end else x for i, x in enumerate(w.own[n]))
            yield "no commitment in the journal at %s, %s" % ("the host's end" if end else "the member's end", n), w
        # the member's own commitment changed and every program naming the changed one
        t = L.CL.parse_tx(bytes.fromhex(v.own[n][0].hex))
        ins, outs = [(i["prev_txid"], i["prev_vout"], i["sequence"]) for i in t["inputs"]], [(o["value"], o["script"]) for o in t["outputs"]]
        for what, i2, o2 in (("a satoshi less for its first output", ins, [(outs[0][0] - 1, outs[0][1])] + outs[1:]),
                             ("another input", [("ab" * 32,) + ins[0][1:]], outs)):
            w = copy.deepcopy(v)
            w.own[n][0].hex = ser_tx(3, i2, o2)
            w.own[n][0].txid = txid(w.own[n][0].hex)
            w.txids[n] = (w.txids[n][0], (w.own[n][0].txid,) * 2)
            yield "the member's own commitment with %s, %s" % (what, n), w
        w = copy.deepcopy(v)
        w.own[n][0].keys["member.delayed"] = "02" + "ee" * 32
        yield "the member's own commitment to another's key, %s" % n, w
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


def child(parent, vout, *coins, out=(0, "6a03000000")):
    """A transaction on an anchor; alone and with that output, the anchor-only child."""
    return ser_tx(3, [(txid(parent), vout, 0xfffffffd)] + [(c, 0, 0xfffffffd) for c in coins], [out])


def chain(k, f, work, label, commits=None, extra=(), groups=None, root=ROOT, node=NODE):
    """The end of run 1 on a made-up chain, read by tools/chain-ledger.py: (it passed, what it said)."""
    raws = {n: f.raw(n) for n in NAMES}
    on = commits or raws
    paths = {"/blocks/tip/height": "900"}
    txs = [(COIN, 700), (FUND, 710), (root, 850), (node, 852)] + [(on[n], 860) for n in NAMES] + list(extra)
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
    r = SimpleNamespace(rt=SimpleNamespace(url="fixture:" + fixture), funding=txid(FUND),
                        change=(CHANGE, S.COIN_SAT - S.FUNDING_SAT - 16), fund_fee=16, w=SimpleNamespace(work=work))

    def ledger(g, expect):
        return S.ledger(r, label, [x for x in g if groups is None or x[0] in groups],
                        [x for x in expect if groups is None or x[0] in groups or x[0] in ("anchor", "fees")])
    return k.chain_end(ledger, r.funding, raws, S.TREE_TXS, S.TREE_TX_FEE)


def said(name, *txs):
    """The lines a program prints for what it broadcasts: a transaction, or a (parent, child) pair sent as a package."""
    out = ["node-log something else"]
    for t in txs:
        whole = "".join(t) if isinstance(t, tuple) else t
        out.append("%s test-broadcast-%s len=%d %shex=%s" % (name, "package" if isinstance(t, tuple) else "raw", len(whole) // 2,
                                                            "parent_len=%d " % (len(t[0]) // 2) if isinstance(t, tuple) else "", whole))
    return out


def broadcast_checks(f):
    """What the host sent in run 1, read from its lines."""
    plain = [f.raw(m) for m in NAMES]
    must, every = [txid(x) for x in (FUND, ROOT, NODE, *plain)], (FUND, ROOT, NODE, *plain)

    def bad(*txs):
        return L.sent_problems(L.broadcasts(said("host-1", *txs)), must)
    late = (FUND, (ROOT, child(ROOT, 2)), NODE, plain[0], (plain[1], child(plain[1], 2)), plain[2])
    check(bad(*every) == [] and bad(*late) == [], "all that the host must send, alone or with an anchor's child, and nothing else: taken")
    old = run(p11={"times": 0})[1].raw("m2")
    for what, txs in (("nothing read", ()), ("the root never sent", every[:1] + every[2:]), ("a commitment never sent", every[:-1]),
                      ("m2's older state, alone", every + (old,)), ("m2's older state as a package", every + ((old, child(old, 2)),)),
                      ("a child that pays somebody", every + ((ROOT, child(ROOT, 2, out=(100, STRANGER))),)),
                      ("a child with another coin", every + ((ROOT, child(ROOT, 2, "99" * 32)),)),
                      ("a child of a transaction nobody named", every + (child(COIN, 0),))):
        check(bad(*txs), "planted in what the host sent, %s: refused (%s)" % (what, bad(*txs)[:1]))
    for what, line in (("a third form", "x test-broadcast-other len=1 hex=00"), ("a length that is not the bytes'", "x test-broadcast-raw len=9 hex=00"),
                       ("a package with no parent's length", said("h", (ROOT, child(ROOT, 2)))[1].replace("parent_len=", "p="))):
        try:
            L.broadcasts([line])
            known = True
        except L.Unnamed:
            known = False
        check(not known, "planted, a broadcast line of %s: not passed over" % what)


def main():
    work = os.path.abspath(sys.argv[1])
    os.makedirs(work, exist_ok=True)
    k, f = run()
    check(k.problems(f.view()) == [], "the run's payments, done right, agree (%s)" % k.problems(f.view()))
    check(k.bal == {"m1": 6619, "m2": 2309, "m3": 6042} and k.given == 15000 and k.earned == 30,
          "worked by hand: 6,619, 2,309 and 6,042; the host gave 15,000 and earned 30 (%s, %d, %d)" % (k.bal, k.given, k.earned))
    check([k.cost(s) for s in (21, 2300, 1000, 999)] == [23, 2304, 1002, 1001] and k.just_over(2309) == 2306,
          "worked by hand: the fee is 1,000 msat and 0.1 %, rounded up to the satoshi")

    # the planted errors, in what the programs do; m1's payment of 2,300 is payment 4
    for what, plant in (("a payment sent twice", {"times": 2}), ("a missing fee", {"fee": 0}), ("a fee one satoshi short", {"fee": 3}),
                        ("a fee one satoshi over", {"fee": 5})):
        k2, f2 = run(p4=plant)
        check(k2.problems(f2.view()), "planted, %s: refused (%s)" % (what, k2.problems(f2.view())[:1]))
    k2, f2 = run(p2={"times": 2})
    check(k2.problems(f2.view()), "planted, the host's own payment sent twice: refused")
    # in the ledger itself
    try:
        k.paid("m1", "m2", 2300, "%016x" % 4)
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
    # dust: 200 sat are paid as 330, the host giving the difference
    k2, f2 = book(), Fake()
    k2.host_paid("m2", 200, "dust")
    f2.move("host", "m2", 200, "dust")
    outs = [o["value"] for o in L.CL.parse_tx(bytes.fromhex(f2.view().own["m2"][0].hex))["outputs"]]
    check(k2.problems(f2.view()) == [] and outs[0] == 330 and k2.commitment("m2")[0] == 330,
          "a balance of 200 is an output of 330 on both commitments (%s)" % k2.problems(f2.view()))
    # one satoshi off, anywhere
    n = 0
    for what, w in altered(f.view()):
        n += 1
        check(k.problems(w), "planted, %s: refused" % what)
    check(n == 75, "%d alterations tried" % n)
    v = f.view()
    v.own["m1"] = (own("m1", OC.MEMBER, f.b["m1"], stranger=True), v.own["m1"][1])
    v.txids["m1"] = (v.txids["m1"][0], (v.own["m1"][0].txid,) * 2)
    check(any("its keys changed" in p for p in k.problems(v)), "planted, m1's own commitment pays m1's output to a stranger: refused")
    v = f.view()
    v.own["m2"] = (own("m2", OC.MEMBER, f.b["m2"], pending=1), v.own["m2"][1])
    check(any("pending" in p for p in k.problems(v)), "planted, a payment pending on m2's own commitment alone: refused")
    v = f.view()
    v.live = {m: (b[0], None) for m, b in v.live.items()}
    v.txids = {m: ((None, t[0][1]), (t[1][0], None)) for m, t in v.txids.items()}
    check(k.problems(v), "a host that does not answer is refused")
    v.gone = {"host"}
    check(k.problems(v) == [], "and passed over once the test itself stopped it for good")
    v.journal["m1"] = (6619, 6620)
    check(k.problems(v), "its journal is still compared")
    v = f.view()
    v.raw["m1"] = v.raw["m1"].replace(SCRIPT["m1"], STRANGER)
    v.txids["m1"] = ((txid(v.raw["m1"]),) * 2, v.txids["m1"][1])
    check(any("payout script" in p for p in k.problems(v)), "planted, the member's output paid to another script: refused")
    v = f.view()
    v.raw["m2"] = v.raw["m2"].replace(L.flip(PLACE["m2"][0]) + "00000000", L.flip(PLACE["m3"][0]) + "01000000")
    v.txids["m2"] = ((txid(v.raw["m2"]),) * 2, v.txids["m2"][1])
    check(any("channel output" in p for p in k.problems(v)), "planted, m2's commitment over m3's output: refused")

    broadcast_checks(f)

    # the chain at the end
    for what, fee, to, right in (("16 sat, its change the host's", 16, CHANGE, True), ("15 sat", 15, CHANGE, False), ("17 sat", 17, CHANGE, False),
                                 ("31 sat", 31, CHANGE, False), ("16 sat, its change a stranger's", 16, STRANGER, False),
                                 ("16 sat, its change at a receive address", 16, PW.scripts("host")[1], False)):
        got = []
        r = SimpleNamespace(ok=lambda c, _: got.append(bool(c)))
        S.funded(r, {"vsize": 153, "vout": [{"scriptPubKey": {"hex": "51"}, "value": S.FUNDING_SAT / 1e8},
                                            {"scriptPubKey": {"hex": to}, "value": (S.COIN_SAT - S.FUNDING_SAT - fee) / 1e8}]})
        check(all(got) == right and r.fund_fee == fee, "a funding of 153 vB that pays %s is %s" % (what, "taken" if right else "refused"))
    ok, err = chain(k, f, work, "right")
    check(ok, "the chain, ended right, agrees to the satoshi (%s)" % err)
    _, expect = k.chain_forced({m: f.raw(m) for m in NAMES}, S.TREE_TXS, S.TREE_TX_FEE)
    check(sum(x for _, x in expect) == S.FUNDING_SAT and dict(expect)["fees"] == 85 and dict(expect)["anchor"] == 1200,
          "%d = the members, the host, 5 anchors and 85 of fees" % S.FUNDING_SAT)
    plain = {m: f.raw(m) for m in NAMES}
    late = [(child(ROOT, 2), 850), (child(plain["m2"], 2), 860)]
    for n, kids in ((1, late[:1]), (2, late)):
        ok, err = chain(k, f, work, "late", extra=kids)
        check(ok, "%d steps a block late, each with its anchor's own child: the same money, %d of it fees (%s)" % (n, 85 + 240 * n, err))
    for what, commits, words in (
            ("one satoshi moved from the host to m1", {**plain, "m1": f.raw("m1", off=1)}, "m1 is 6620"),
            ("a commitment that pays a satoshi less fee", {**plain, "m3": f.raw("m3", fee=16)}, "fees is 100, expected 101"),
            ("m2's older state", {**plain, "m2": run(p11={"times": 0})[1].raw("m2")}, "m2 is 4613")):
        ok, err = chain(k, f, work, "planted", commits)
        check(not ok and words in err, "planted on the chain, %s: refused (%s)" % (what, err[-120:]))
    ok, err = chain(k, f, work, "nogroup", {**plain, "m1": f.raw("m1").replace(SCRIPT["m1"], STRANGER)})
    check(not ok and "in no group" in err, "planted on the chain, an output in no group: refused (%s)" % err[:120])
    ok, err = chain(k, f, work, "unnamed", groups=["m1", "m2", "host-m1", "host-m2", "host-m3"])
    check(not ok and "in no group" in err, "planted in the groups, m3 left out: refused")
    theft = ser_tx(2, [(txid(plain["m1"]), 1, 0)], [(6000, STRANGER)])
    ok, err = chain(k, f, work, "theft", extra=[(theft, 870)])
    check(not ok and "in no group" in err, "planted on the chain, m1's output taken by a stranger: refused")
    for who in ("the host", "m1"):
        coin = ser_tx(2, [(("66" if who == "m1" else "55") * 32, 0, 0xfffffffd)], [(5000, CHANGE if who == "the host" else PW.scripts("m1")[9])])
        paid = child(plain["m2"], 2, txid(coin))
        ok, err = chain(k, f, work, "foreign", extra=[(coin, 800), (paid, 860)])
        check(not ok and "somebody's" in err, "planted on the chain, a coin of %s pays a child's fee: refused (%s)" % (who, err[:120]))
    ok, err = chain(k, f, work, "moved", {**plain, "m1": f.raw("m1", fee=18), "m3": f.raw("m3", fee=16)})
    check(not ok and "none the run names" in err, "planted on the chain, a satoshi of fee moved from one commitment to another: refused (%s)" % err[:120])
    k2 = book()
    k2.bal = dict(k.bal)
    root = ser_tx(3, [(txid(FUND), 0, 1)], [(S.CAPACITY, "5120" + "f1" * 32), (NODE_SAT - 1, "5120" + "f2" * 32), (S.ANCHOR_SAT, L.P2A)])
    node = ser_tx(3, [(txid(root), 1, 1)], [(S.CAPACITY, "5120" + "f3" * 32), (S.CAPACITY, "5120" + "f4" * 32), (S.ANCHOR_SAT, L.P2A)])
    place = {"m1": (txid(root), 0), "m2": (txid(node), 0), "m3": (txid(node), 1)}
    PLACE.update(place)
    k2.funding = place
    ok, err = chain(k2, f, work, "tree", root=root, node=node)
    check(not ok and err.count("the fee of") == 2, "planted on the chain, a satoshi of fee moved between the two tree transactions: refused (%s)" % err[:120])
    return check.result("program_pay_ledger", work)


if __name__ == "__main__":
    sys.exit(main())
