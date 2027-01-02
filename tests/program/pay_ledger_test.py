#!/usr/bin/env python3
"""program_pay_ledger: the stage 1 run's expected ledger (pay_ledger.py) against made-up programs and a made-up chain,
each planted error of which must make it fail. No program and no node runs.

    python3 -I pay_ledger_test.py WORK_DIR [--part=payments | --part=keys | --part=chain]

With no part, all of it. As three tests: program_pay_ledger, program_pay_ledger_keys and program_pay_ledger_chain.

The programs here (Fake) do the run's own payments with their own arithmetic and answer as the real ones do: balances,
commitments, journals; a commitment in a journal is a saved state of the engine, built and read by the run's own code
(own_commit.py), its keys those the parties' words give and its signature a real one by the two factory keys. The chain is a recorded set of answers read by the real tools/chain-ledger.py, through the run's own
call of it (solo_factory_regtest.ledger) and its own reading of the answer (pay_ledger.Book.chain_end). Every error the
two reviews of the run planted is here or in solo_payments_dry.py and run_dates.py, each refused by name.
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
NET, FACTORY = "regtest", (3, 1)                          # the factory keys' indexes, the host's and a member's
CHANNEL_C = {n: {"host": 4 + i, n: 1} for i, n in enumerate(NAMES)}     # each side's index of n's channel


@functools.lru_cache(maxsize=None)
def channel_secret(n):
    """The secret of n's channel output: what the host and the member have together (BIP 327's sum, BIP 86's tweak)."""
    R, pks = OC.R, [PW.public("host", NET, 2, 0, FACTORY[0]), PW.public(n, NET, 0, 0, FACTORY[1])]
    L2 = R.tagged("KeyAgg list", b"".join(pks))
    a = int.from_bytes(R.tagged("KeyAgg coefficient", L2 + pks[0]), "big")
    d = (a * PW.secret("host", NET, 2, 0, FACTORY[0]) + PW.secret(n, NET, 0, 0, FACTORY[1])) % R.N
    q = R.pub(d)
    d = d if q[1] % 2 == 0 else R.N - d
    return (d + int.from_bytes(R.tagged("TapTweak", R.xonly(q)), "big")) % R.N


CHANNEL = {n: "5120" + OC.R.xonly(OC.R.pub(channel_secret(n))).hex() for n in NAMES}
STRANGER, CHANGE = "5120" + "ee" * 32, PW.scripts("host", 1)[1]


def txid(raw):
    return L.CL.parse_tx(bytes.fromhex(raw))["txid"]


COIN = ser_tx(2, [("77" * 32, 0, 0xfffffffd)], [(S.COIN_SAT, CHANGE)])
FUND = ser_tx(2, [(txid(COIN), 0, 0xfffffffd)], [(S.FUNDING_SAT, "5120" + "f0" * 32), (S.COIN_SAT - S.FUNDING_SAT - 16, CHANGE)])
NODE_SAT = 2 * S.CAPACITY + S.ANCHOR_SAT + S.TREE_TX_FEE
ROOT = ser_tx(3, [(txid(FUND), 0, 1)], [(S.CAPACITY, CHANNEL["m1"]), (NODE_SAT, "5120" + "f2" * 32), (S.ANCHOR_SAT, L.P2A)])
NODE = ser_tx(3, [(txid(ROOT), 1, 1)], [(S.CAPACITY, CHANNEL["m2"]), (S.CAPACITY, CHANNEL["m3"]), (S.ANCHOR_SAT, L.P2A)])
PLACE = {"m1": (txid(ROOT), 0), "m2": (txid(NODE), 0), "m3": (txid(NODE), 1)}


N_OWN = 5                                                 # every commitment's number here


def saved(n, side, balance, pending=0, keys=None, terms=None):
    """The engine's state of n's channel, as the journal of `side` holds it. keys: {name as own_commit.keys has it, or
    "point": the key there instead}; terms: {name: the number there instead}."""
    keys, at = keys or {}, (bytes.fromhex(L.flip(PLACE[n][0])), PLACE[n][1])
    s = OC.State(funding_vout=at[1], member_balance=balance, n_htlcs=pending, **dict(
        {"funding_amount": S.CAPACITY, "payout_reserve": 253, "W": 144, "W_host": 144, "commit_feerate": 100, "penalty_rate": 10000,
         "claim_delay": 144}, **(terms or {})))
    mine = PW.member_point(n, NET, CHANNEL_C[n][n], *at, N_OWN) if side == OC.MEMBER else OC.R.ser(OC.R.pub(HOST_SECRET))
    for k, v in (("funding_txid", at[0]), ("pcp_host", keys.get("point", mine)), ("pcp_member", keys.get("point", mine)),
                 ("member_K", keys.get("member.K", MEMBER_K[n]))):
        getattr(s, k)[:] = v
    for who, party in (("host", "host"), ("member", n)):
        for k, v in PW.channel_keys(party, NET, CHANNEL_C[n][party]).items():
            getattr(getattr(s, who), k)[:] = keys.get("%s.%s" % (who, k), bytes.fromhex(v))
    return s


HOST_SECRET = 0x5ec4e7


def own(n, side, balance, secret=None, **how):
    """That side's own commitment, signed by the channel's key, or by another `secret`."""
    o = OC.Own(saved(n, side, balance, **how), side, True, bytes(64), N_OWN, HOST_SECRET.to_bytes(32, "big") if side == OC.HOST else None)
    if o.tx is not None:
        sig = OC.R.schnorr_sign(OC.R.sighash(o.tx, [(S.CAPACITY, bytes.fromhex(CHANNEL[n]))], 0, 0), secret or channel_secret(n), bytes(32))
        o.tx["ins"] = [o.tx["ins"][0][:3] + ([sig],)]
        o.hex = OC.R.tx_ser(o.tx).hex()
    return o


HOST_SCRIPT = {n: L.CL.parse_tx(bytes.fromhex(own(n, OC.HOST, 0).hex))["outputs"][0]["script"] for n in NAMES}


class Fake:
    """The four programs: they move the money themselves, by what they were told, and never read the ledger.
    plants: {(member, "member" or "host"): what own() is given for that end's commitment}, from the start on."""

    def __init__(self, plants=None):
        self.plants = plants or {}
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
        both = {n: tuple(own(n, side, b, **self.plants.get((n, who), {})) for who, side in (("member", OC.MEMBER), ("host", OC.HOST)))
                for n, b in self.b.items()}
        raw = {n: x[1].hex for n, x in both.items()}
        return L.View({n: (b, b) for n, b in self.b.items()}, {n: (b, b) for n, b in self.b.items()},
                      {n: ((txid(raw[n]),) * 2, (x[0].txid,) * 2) for n, x in both.items()}, raw, both, copy.deepcopy(self.pays))


def book():
    """As the run makes it: nothing of a program's is given to it but the channels' outputs (pay_steps.identify)."""
    k = L.Book(NAMES, S.CAPACITY, BASE, PPM, PW.Words(NET))
    k.scripts, k.funding = dict(SCRIPT), dict(PLACE)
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
        for end in (0, 1):
            for key in sorted(v.own[n][end].keys):
                w = copy.deepcopy(v)
                w.own[n][end].keys[key] = "02" + "ee" * 32
                yield "another's key as %s in the commitment of %s, %s" % (key, "the host" if end else "the member", n), w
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


def key_checks():
    """Keys that are nobody's of the run, in either end's view or in both, from the first comparison on and later: each is
    refused, and named. The ledger has no view to compare with but the words."""
    alien, k = point("stranger"), book()
    check(k.problems(Fake().view()) == [] and not k.keys, "every balance 0, every key by the words: taken, at the first look")
    names = ["host." + x for x in ("anchor", "delayed", "htlc", "payment", "revocation")] + \
            ["member." + x for x in ("anchor", "delayed", "htlc", "revocation", "K")] + ["point"]
    later, n = run(), 0
    later[0].settled(later[1].view())
    for key in names:
        says = {"member.K": "the member's key K", "point": "per-commitment point"}.get(
            key, ("the host's key " if key[0] == "h" else "the member's key ") + key.split(".")[-1])
        for ends in (("member",), ("host",), ("member", "host")):
            plants = {("m1", e): {"keys": {key: alien}} for e in ends}
            for when, (k2, f2) in (("from the start", (book(), Fake(plants))), ("later", (later[0], copy.deepcopy(later[1])))):
                f2.plants = plants
                bad = [p for p in k2.problems(f2.view()) if "no words of the run give: " in p and says in p]
                n += check(len(bad) == len(ends) and all("m1's channel" in p for p in bad),
                           "planted, a stranger's key as %s in the view of %s, %s: refused by name (%s)" % (key, " and ".join(ends), when, bad[:1]))
    check(n == 66, "%d of 66 strangers' keys refused" % n)

    def refused(what, words, k2, f2):
        bad = k2.problems(f2.view())
        check(any(words in p for p in bad), "planted, %s: refused by name (%s)" % (what, bad[:1]))

    both = (("m1", "member"), ("m1", "host"))
    refused("the whole of m1's side a stranger's, at both ends, from the start", "the member's key delayed", book(), Fake(
        {e: {"keys": dict({"member." + x: point("s" + x) for x in ("anchor", "delayed", "htlc", "revocation")})} for e in both}))
    m2 = PW.channel_keys("m2", NET, 1)["delayed"]
    refused("m2's key in m1's commitment, from the start", "the member's key delayed", book(), Fake({e: {"keys": {"member.delayed": bytes.fromhex(m2)}} for e in both}))
    refused("a signature by a stranger on m1's own commitment", "the signature", book(), Fake({both[0]: {"secret": 8}}))
    for what, v in (("W_host", 65535), ("W", 1), ("claim_delay", 1), ("commit_feerate", 101), ("penalty_rate", 1), ("payout_reserve", 0)):
        refused("%s %d in both views, from the start" % (what, v), "has %s %d, the terms" % (what, v), book(), Fake({e: {"terms": {what: v}} for e in both}))
    k2 = book()
    k2.scripts["m3"] = "5120" + "cc" * 32
    refused("a payout script nobody can spend, named so by m3's own journal", "m3's payout script is none its words give", k2, Fake())
    k2, f2 = book(), Fake()
    k2.settled(f2.view())
    again = {"member." + x: bytes.fromhex(v) for x, v in PW.channel_keys("m1", NET, 9).items()}
    for e in both:
        f2.plants[e] = {"keys": dict(again, **({"point": PW.member_point("m1", NET, 9, bytes.fromhex(L.flip(PLACE["m1"][0])), 0, N_OWN)}
                                                if e[1] == "member" else {}))}
    refused("m1's keys changed for others of its own words", "its keys changed", k2, f2)
    shared = {"host." + x: bytes.fromhex(v) for x, v in PW.channel_keys("host", NET, CHANNEL_C["m1"]["host"]).items()}
    refused("the host's keys of m1's channel in m2's too", "keys of one index", book(), Fake({("m2", e): {"keys": shared} for e in ("member", "host")}))
    f2 = Fake()
    PLACE["m2"], was = PLACE["m3"], PLACE["m2"]
    v = f2.view()
    PLACE["m2"] = was
    check(any("is of another output" in p for p in book().problems(v)), "planted, both of m2's commitments over m3's output: refused")
    # channel.md CN-1d, worked out with openssl from its text, not by the code here: SHA-256("gazpacho/solo-alias", the
    # bytes 00 to 1f, the index as u32, big-endian), its first 8 bytes. A node shows that txid the other way round.
    shown = bytes(range(32))[::-1].hex()
    got = [OC.name(shown, i, True) for i in (0, 1, 258)]
    check(got == ["7a6d87e847da0c5c", "95749139120d32b8", "c95afc57eb71f2d5"], "a solo channel's name in the lines is the specification's (%s)" % got)
    check(OC.name(shown, 0, False) == "0001020304050607", "a leaf pair's is its id's first 8 bytes")


def product_checks():
    """own_commit.py's products of the generator, from its table, are those of the reference's own multiplication."""
    ks = [0, 1, 2, 15, 16, 17, 255, 1 << 255, OC.R.N - 1, OC.R.N, OC.R.N + 5, HOST_SECRET] + \
         [int.from_bytes(hashlib.sha256(b"product %d" % i).digest(), "big") for i in range(12)]
    check(all(OC.R.pmul(OC.R.G, x) == OC.plain_pmul(OC.R.G, x) for x in ks), "%d products of the generator are the reference's own" % len(ks))
    q = OC.plain_pmul(OC.R.G, HOST_SECRET)
    check(all(OC.R.pmul(q, x) == OC.plain_pmul(q, x) for x in ks) and OC.R.pmul(None, 5) is None, "and %d of another key" % len(ks))


def wallet_answers():
    """What a wallet's API may answer, and whether the run takes it for the one coin (local-api.md 18)."""
    coin = {("ab" * 32, 1): 6619}
    at = [{"txid": "ab" * 32, "vout": 1, "amount_sat": 6619, "confirmations": 3, "held_for": None}]
    right = {"state": "complete", "free_sat": 6619, "unconfirmed_sat": 0, "set_aside_sat": 0, "coins": at, "as_of_height": 900}
    status = {"coins": {"state": "complete"}, "money": {"on_chain_free_sat": 6619, "set_aside_sat": 0}}
    none = dict.fromkeys(("free_sat", "unconfirmed_sat", "set_aside_sat", "as_of_height"))
    old = {k: v for k, v in right.items() if k != "state"}
    check(PW.says(right, status, coin, True) and PW.says(right, status, coin, False), "a wallet that has read its coins and shows that one: taken")
    check(not PW.says(old, {}, coin, False) and not PW.says(old, status, coin, True), "an answer with no state: neither a host's nor a member's")
    for what, w, s in (("not open, no figure", dict(right, state="not_open", coins=[], **none), {"coins": None, "money": {"on_chain_free_sat": None}}),
                       ("0 and no coin, as a member answers today", dict(old, free_sat=0, coins=[]), status),
                       ("still reading, no figure", dict(right, state="scanning", coins=[], **none), status),
                       ("still reading again, the figures of the last read", dict(right, state="scanning"), status),
                       ("read in part", dict(right, state="incomplete"), status),
                       ("the amount, and no coin", dict(right, coins=[]), status), ("the coin, and a satoshi more", dict(right, free_sat=6620), status),
                       ("the coin set aside", dict(right, free_sat=0, set_aside_sat=6619), status),
                       ("the coin unconfirmed", dict(right, free_sat=0, unconfirmed_sat=6619), status),
                       ("another output of that transaction", dict(right, coins=[dict(at[0], vout=0)]), status),
                       ("the wallet right, the status 0", right, {"coins": {"state": "complete"}, "money": {"on_chain_free_sat": 0}}),
                       ("the wallet right, the status not read", right, {"coins": None, "money": {"on_chain_free_sat": None}}),
                       ("no answer", None, None)):
        check(not PW.says(w, s, coin, True), "planted, a member's wallet that says %s: refused" % what)
    check(not PW.says(dict(right, state="not_open", coins=[], **none), {}, {}, True) and not PW.says(dict(old, free_sat=0, coins=[]), {}, {}, True),
          "and a wallet that is not open, or says 0 with no state, is not taken for an empty one either")


def payment_checks(k, f):
    bad = k.problems(f.view())
    check(bad == [], "the run's payments, done right, agree (%s)" % bad)
    check(k.bal == {"m1": 6619, "m2": 2309, "m3": 6042} and k.given == 15000 and k.earned == 30,
          "worked by hand: 6,619, 2,309 and 6,042; the host gave 15,000 and earned 30 (%s, %d, %d)" % (k.bal, k.given, k.earned))
    check([k.cost(s) for s in (21, 2300, 1000, 999)] == [23, 2304, 1002, 1001] and k.just_over(2309) == 2306,
          "worked by hand: the fee is 1,000 msat and 0.1 %, rounded up to the satoshi")

    # the planted errors, in what the programs do; m1's payment of 2,300 is payment 4
    for what, plant in (("a payment sent twice", {"times": 2}), ("a missing fee", {"fee": 0}), ("a fee one satoshi short", {"fee": 3}),
                        ("a fee one satoshi over", {"fee": 5})):
        k2, f2 = run(p4=plant)
        bad = k2.problems(f2.view())
        check(bad, "planted, %s: refused (%s)" % (what, bad[:1]))
    k2, f2 = run(p4={"fee": 5}, p5={"fee": 3})
    check(k2.problems(f2.view()), "planted, a fee one satoshi over at one payment and under at the next: refused")
    for what, moved in (("10 sat of m3's credited to m1 at every end alike", {"m3": -10, "m1": 10}), ("m1 a satoshi over at both ends", {"m1": 1}),
                        ("m1 a satoshi under at both ends", {"m1": -1})):
        k2, f2 = run()
        for m, d in moved.items():
            f2.b[m] += d
        check(any("ledger" in p for p in k2.problems(f2.view())), "planted, %s: refused" % what)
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
    v = f2.view()
    outs, bad = [o["value"] for o in L.CL.parse_tx(bytes.fromhex(v.own["m2"][0].hex))["outputs"]], k2.problems(v)
    check(bad == [] and outs[0] == 330 and k2.commitment("m2")[0] == 330,
          "a balance of 200 is an output of 330 on both commitments (%s)" % bad)
    # one satoshi off, anywhere
    n = 0
    for what, w in altered(f.view()):
        n += 1
        check(k.problems(w), "planted, %s: refused" % what)
    check(n == 72 + 60, "%d alterations tried" % n)


def view_checks(k, f):
    for what, seq, drop in (("a relative lock on the host's commitment", 2, 0), ("no anchor on the host's commitment", 1, 1)):
        v = f.view()
        t = L.CL.parse_tx(bytes.fromhex(v.raw["m1"]))
        v.raw["m1"] = ser_tx(3, [(*PLACE["m1"], seq)], [(o["value"], o["script"]) for o in t["outputs"] if not drop or o["script"] != L.P2A])
        v.txids["m1"] = ((txid(v.raw["m1"]),) * 2, v.txids["m1"][1])
        bad = k.problems(v)
        check(bad, "planted, %s: refused (%s)" % (what, bad[:1]))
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


def chain_checks(k, f, work):
    """The chain at the end of run 1, and the funding it starts from."""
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
            ("m1 a satoshi short", {**plain, "m1": f.raw("m1", off=-1)}, "m1 is 6618"),
            ("a commitment that pays a satoshi more fee", {**plain, "m3": f.raw("m3", fee=18)}, "fees is 102, expected 101"),
            ("m1 and m2 paid each other's output", {**plain, "m1": plain["m1"].replace(SCRIPT["m1"], SCRIPT["m2"]),
                                                    "m2": plain["m2"].replace(SCRIPT["m2"], SCRIPT["m1"])}, "m1 is 2309"),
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
    kid = child(plain["m2"], 2)
    for what, extra in (("an anchor taken by a stranger", [(child(plain["m2"], 2, out=(240, STRANGER)), 860)]),
                        ("a child of a child", [(kid, 860), (child(kid, 0), 861)])):
        ok, err = chain(k, f, work, "anchor", extra=extra)
        check(not ok, "planted on the chain, %s: refused (%s)" % (what, err[:120]))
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


PARTS = {"payments": "program_pay_ledger", "keys": "program_pay_ledger_keys", "chain": "program_pay_ledger_chain"}


def main():
    part = sys.argv[2][7:] if len(sys.argv) == 3 and sys.argv[2].startswith("--part=") else None
    if len(sys.argv) > 2 and part not in PARTS:
        print("usage: pay_ledger_test.py WORK_DIR [--part=%s]" % " | --part=".join(PARTS))
        return 2
    work = os.path.abspath(sys.argv[1])
    os.makedirs(work, exist_ok=True)
    k, f = run()
    if part in (None, "payments"):
        payment_checks(k, f)
    if part in (None, "keys"):
        product_checks()
        key_checks()
        wallet_answers()
    if part in (None, "payments"):
        view_checks(k, f)
        broadcast_checks(f)
    if part in (None, "chain"):
        chain_checks(k, f, work)
    return check.result(PARTS[part or "payments"], work)


if __name__ == "__main__":
    sys.exit(main())
