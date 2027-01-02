#!/usr/bin/env python3
"""program_solo_payments_dry: the two endings of the stage 1 run (solo_payments_regtest.py), their own code from the last
payment to the last check, over a made-up factory that does everything right, and then over one thing wrong at a time.

    python3 -I solo_payments_dry.py WORK_DIR [--part=steps | --part=stays | --part=gone]

With no part, all of it. As three tests: program_solo_payments_dry, the steps before the endings and every run that is
right; program_solo_payments_dry_stays and program_solo_payments_dry_gone, what is planted in each ending.

The real run takes long, and a right one shows only that it can pass. This says also that it fails when it should, in
seconds: no program and no node runs here, so it says nothing about the programs. The factory (World) keeps a tip, a chain
served to the real tools/chain-ledger.py, each program's lines, and refuses payments by the dates written out below as
heights before E, not by run_dates.py. The balances, commitments and journals are pay_ledger_test.py's.
"""
import json
import os
import sys
import threading
from types import SimpleNamespace

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hostpay as HP  # noqa: E402
import own_commit as OC  # noqa: E402
import pay_ledger as L  # noqa: E402
import pay_ledger_test as T  # noqa: E402
import pay_steps as P  # noqa: E402
import pay_wallet as PW  # noqa: E402
import run_dates as RD  # noqa: E402
import solo_factory_regtest as S  # noqa: E402
import solo_payments_regtest as N  # noqa: E402
from gzp_harness import Checks, Proc  # noqa: E402
from regtest_kit import ser_tx  # noqa: E402

check = Checks()
E = 1000
FORCE_BY = {"m1": 22, "m2": 28, "m3": 28}
OWN_STOP, HOST_STOP = {"m1": 34, "m2": 40, "m3": 40}, {"m1": 28, "m2": 34, "m3": 34}
ASKS = {"m1": 40, "m2": 46, "m3": 46}
START = 36                                         # the host may begin at E - 36: the terms' wind-down
ROOT, NODE = T.ROOT, T.NODE                        # each channel's output by its two parties' words: every signature is a real one


class Said(Proc):
    """A program of which there is nothing but its lines."""

    def __init__(self, name, lines=()):
        self.name, self.lines, self.cv, self.eof = name, list(lines), threading.Condition(), False
        self.times, self.p = [], SimpleNamespace(args=[], poll=lambda: None)

    def wait_for(self, pattern, timeout=0, start=0):
        return self.find(pattern, start)[1]                     # its lines are all there, or never come


class Served:
    """What the run asks of its node; the chain is written for chain-ledger.py when its url is asked, not at every block."""

    def __init__(self, world):
        self.world, self.cli = world, world.cli

    def esplora(self, p):
        return self.world.paths[p]["body"]

    @property
    def url(self):
        with open(self.world.file, "w") as f:
            json.dump({"paths": self.world.paths}, f)
        return "fixture:" + self.world.file


class World:
    """The chain and the programs, and what run_1_end and run_2_end ask of a Run."""

    def __init__(self, work, label, **wrong):
        self.wrong, self.tip, self.E, self.name = wrong, E - 100, E, label
        self.book, self.fake = T.run()
        room = self.book.cap - self.book.bal["m1"]  # the refusals before the dates leave m1 exactly at the cap
        self.book.paid("m3", "m1", room, "f" * 16)
        self.fake.move("m3", "m1", room, "f" * 16)
        for e in wrong.get("alien", ()):           # m1's own money at a stranger's key, from the start, as both programs say
            self.fake.plants[e] = {"keys": {"member.delayed": T.point("stranger")}}
        if wrong.get("unsigned"):
            self.fake.plants["m1", "member"] = {"secret": 8}
        self.paths, self.raws = {"/blocks/tip/height": str(E - 100)}, {}
        self.file = os.path.join(work, label.replace(" ", "-").replace(",", "") + ".json")
        for n in ("host",) + S.MEMBERS:
            setattr(self, n, Said(n + "-1"))
        ends = [("m", n, OWN_STOP[n]) for n in S.MEMBERS] + [("h", n, HOST_STOP[n]) for n in S.MEMBERS]
        for who, n, stop in ends:
            (self.host if who == "h" else getattr(self, n)).lines.append(
                "chan-terms channel=ch%s depth=1 end=%d x stop=%d force_by=%d"
                % (n, E - 5 * (wrong.get("counts") == (who, n)), E - stop, E - FORCE_BY[n]))
        for n in S.MEMBERS:
            getattr(self, n).lines.append("rec-notice scope=00 from=%d by=%d why=end_of_life" % (E - wrong.get("start", START), E - FORCE_BY[n]))
        self.formed_at = E - 330                   # the terms give E - 14 to E + 34 for a proposal then
        self.ends = {n: E - 5 * (wrong.get("saved") == n) for n in ("host",) + S.MEMBERS}
        self.funding, self.change, self.fund_fee = T.txid(T.FUND), (T.CHANGE, S.COIN_SAT - S.FUNDING_SAT - 16), 16
        self.order = [bytes.fromhex(T.SCRIPT[n]) for n in ("m3", "m1", "m2")]
        self.w = SimpleNamespace(work=work, procs=[self.host] + [getattr(self, n) for n in S.MEMBERS], ports={n: n for n in S.MEMBERS})
        self.clock = SimpleNamespace(net=SimpleNamespace(tip=lambda: self.tip))
        self.rt = Served(self)
        self.queue = []
        self.hosted = True
        self.send(None, T.COIN)
        self.send("host", T.FUND)
        self.block(E - 300)
        self.block(E - 100)

    def ok(self, cond, what):
        return N.check(cond, what)

    def cli(self, _, txid, __):
        t = L.CL.parse_tx(bytes.fromhex(self.raws[txid]))
        return {"txid": txid, "locktime": t["locktime"], "vout": t["outputs"]}

    def put(self, path, body):
        self.paths[path] = {"status": 200, "body": body}

    def send(self, who, raw, kid=None, mined=True):
        """`who` says it sends it (who None: somebody else does), and it waits for the next block."""
        if who and not self.wrong.get("silent"):
            getattr(self, who).lines.extend(T.said(who, (raw, kid) if kid else raw)[1:])
        if mined and raw not in self.raws.values():
            self.queue += [raw] + ([kid] if kid else [])
            self.show(raw, {"confirmed": False})

    def show(self, raw, status):
        t = L.CL.parse_tx(bytes.fromhex(raw))
        self.raws[t["txid"]] = raw
        self.put("/tx/%s/hex" % t["txid"], raw)
        self.put("/tx/%s/status" % t["txid"], json.dumps(status))
        for i in range(len(t["outputs"])):
            self.paths.setdefault("/tx/%s/outspend/%d" % (t["txid"], i), {"status": 200, "body": json.dumps({"spent": False})})
        for i, x in enumerate(t["inputs"]):
            self.put("/tx/%s/outspend/%d" % (x["prev_txid"], x["prev_vout"]), json.dumps({"spent": True, "txid": t["txid"], "vin": i, "status": status}))

    def spender(self, txid, vout):
        return json.loads(self.paths.get("/tx/%s/outspend/%d" % (txid, vout), {"body": '{"spent": false}'})["body"])

    def coins(self, n):
        """What n's wallet would find on the chain."""
        return [o["value"] for raw in self.raws.values() for o in L.CL.parse_tx(bytes.fromhex(raw))["outputs"]
                if o["script"] == T.SCRIPT[n] and not self.wrong.get("blind")]

    def block(self, height):
        self.tip = height
        for raw in self.queue:
            self.show(raw, {"confirmed": True, "block_height": height, "block_hash": "%064x" % height})
        self.queue = []
        self.put("/blocks/tip/height", str(height))

    def to(self, height):
        while self.tip < height:
            self.block(self.tip + 1)
            self.act()
        return True

    def act(self):
        """What the programs do at a new tip: the host its recovery, a step a block; at E each member the distribution."""
        now = {n: self.fake.raw(n) for n in S.MEMBERS}
        if self.wrong.get("unsigned_late") and self.tip == E - START - 1:
            self.fake.plants["m1", "member"] = {"secret": 8}
        if self.wrong.get("member_sent") and self.tip == E - 90:
            self.send("m2", T.run(p11={"times": 0})[1].raw("m2"), mined=False)
        if self.wrong.get("older"):
            now["m2"] = T.run(p11={"times": 0})[1].raw("m2")
        begun = self.tip - (E - self.wrong.get("begins", START))
        if self.hosted and begun == 0:
            self.send("host", ROOT, T.child(ROOT, 2) if self.wrong.get("late") else None)
        if self.hosted and begun == 1:
            self.send("host", NODE)
            self.send("host", now["m1"])
        if self.hosted and begun == 2:
            kid = T.child(now["m2"], 2)
            if self.wrong.get("foreign"):
                coin = ser_tx(2, [("66" * 32, 0, 0)], [(5000, PW.scripts("m1")[9])])
                self.send(None, coin)
                kid = T.child(now["m2"], 2, T.txid(coin))
            self.send("host", now["m2"], kid if self.wrong.get("foreign") or self.wrong.get("late") else None)
            self.send("host", now["m3"])
            if self.wrong.get("older_sent"):
                old = T.run(p11={"times": 0})[1].raw("m2")
                self.send("host", old, T.child(old, 2), mined=False)
        if not self.hosted and self.tip == E:
            share, more = divmod(S.FUNDING_SAT - 240 - S.DISTRIBUTION_FEE, 3)
            outs = [(share + (more if i == 0 else 0), s.hex()) for i, s in enumerate(self.order)]
            dist = ser_tx(3, [(self.funding, 0, 0xfffffffe)], outs + [(240, L.P2A)], E)
            if self.wrong.get("unpaid"):
                outs[2] = (outs[2][0], T.STRANGER)
                dist = ser_tx(3, [(self.funding, 0, 0xfffffffe)], outs + [(240, L.P2A)], E)
            for n in S.MEMBERS:
                if n != self.wrong.get("idle"):
                    self.send(n, dist, T.child(dist, 3))
            if self.wrong.get("more"):
                self.send("m3", self.fake.raw("m3"), mined=False)


class Dry(N.Factory):
    """The run's own Factory; its programs pay and refuse by the dates above."""

    def __init__(self, r):
        self.r, self.check, self.book, self.gone, self.n = r, N.check, r.book, set(), 1000
        self.host = SimpleNamespace(name="host", proc=r.host)
        self.members = {n: SimpleNamespace(name=n, proc=getattr(r, n), chan="ch" + n) for n in S.MEMBERS}
        self.depth = {"m1": 1, "m2": 2, "m3": 2}

    def allowed(self, payer, payee):
        m = payee if payer == "host" else payer
        stop, by = (HOST_STOP if payer == "host" else OWN_STOP)[m], FORCE_BY[m]
        tip = self.r.tip + self.r.wrong.get("early", 0)
        return tip < E - stop and tip + ASKS[payee] + 3 <= E - by

    def view(self):
        v = self.r.fake.view()
        v.gone = self.gone
        return v

    def raw(self, n):
        return self.r.fake.raw(n)

    def everyone(self, step):
        return True

    def check_money(self, step):
        v = self.view()
        bad = self.book.problems(v)
        if not bad:
            self.book.settled(v)
        return self.check(not bad, "%s: the money agrees (%s)" % (step, bad))

    def invoice(self, payee, sat, expires=3600, refused=None, timeout=60):
        if refused:
            self.check("host" in self.gone and refused == "host_offline", "%s issues no invoice" % payee)
            return None
        if self.book.bal[payee] + sat > self.book.cap:
            return self.check(False, "%s issues an invoice of %d (409, above_receivable)" % (payee, sat)) or None
        self.n += 1
        return self.n.to_bytes(8, "big") + bytes(57) + (sat * 1000).to_bytes(8, "big") + ASKS[payee].to_bytes(4, "big") + bytes(94)

    def pay(self, payer, payee, sat, kill=None, block=True):
        ref = self.invoice(payee, sat)[:8].hex()
        if not self.allowed(payer, payee):
            return False
        self.book.host_paid(payee, sat, ref) if payer == "host" else self.book.paid(payer, payee, sat, ref)
        self.r.fake.move(payer, payee, sat, ref)
        return self.check_money("%s pays %s" % (payer, payee))

    def host_pay(self, payee, sat, block=True):
        return b"" if self.pay("host", payee, sat) else None

    def refuse(self, payer, inv, sat, reason, what):
        payee = next(n for n in S.MEMBERS if what.endswith("pays " + n))
        late = self.r.wrong.get("late_stop") == payer
        self.check(not late and not self.allowed(payer, payee) and reason == "too_close_to_end", "%s: refused" % what)

    def host_refuse(self, payee, inv, reason, what):
        self.refuse("host", inv, 0, reason, what)

    def stop(self, party):
        return 0

    def kill(self, party):
        self.r.hosted = False
        if self.r.wrong.get("gone_sent"):          # the host's last word: m2's older commitment, never mined
            self.r.send("host", T.run(p11={"times": 0})[1].raw("m2"), mined=False)

    def up(self, name):
        return name not in self.gone

    def start(self, party, extra=()):
        lines = ["lwatch state=watcher_locked x", "lwatch-bundle-entry index=0 x end_height=%d x solo=1" % E] if extra else \
            ["member-payout-wallet opened"] + ["wallet-coins count=1 total_sat=%d" % sat for sat in self.r.coins(party.name)]
        party.proc = Said("%s-%d" % (party.name, 2 + len(self.r.w.procs)), lines)
        self.r.w.procs.append(party.proc)
        setattr(self.r, party.name, party.proc)
        return party.proc


def go(work, label, end, **wrong):
    """What the run's own checks refuse, in order."""
    bad = []

    def rec(cond, what):
        if not cond:
            bad.append(what)
        return bool(cond)
    N.check = rec
    r = World(work, label, **wrong)
    real = PW.shows, PW.spend, PW.Api
    PW.shows = lambda port, coins, timeout=60, member=False: (member and not wrong.get("api"), "made up")
    PW.Api = lambda port: SimpleNamespace(address=lambda: (200, None) if wrong.get("address") else (501, "not_in_this_release"))
    PW.spend = lambda rt, who, coin, label: (wrong.get("stuck") != who, "made up")
    try:
        f = Dry(r)
        N.end_date(r, f)                           # as case() asks it, before either ending
        end(r, f)
    finally:
        PW.shows, PW.spend, PW.Api = real
    return bad


def first_steps():
    """Two steps the run takes before either ending, which stopped the first trial over a real factory."""
    given = []
    f = SimpleNamespace(host=SimpleNamespace(proc=None), _call=lambda p, code, *args: given.append(dict(args)[12].hex()) or (0, (202, None), None),
                        members={"m1": SimpleNamespace(chan="aa" * 8, id="bb" * 32), "m2": SimpleNamespace(chan="cc" * 8)})
    for n in f.members:
        HP.host_send(f, n, b"")
    check(given == ["bb" * 32, "cc" * 8], "the host's payment names a channel by its whole id, not its name in the lines; by that only where no id is known (%s)" % given)
    tx, N.check = {"txid": T.txid(T.FUND), "vout": []}, lambda cond, what: bool(cond)
    for what, late, refused, want in (("there at once", 0, None, tx), ("there at the fourth look", 3, None, tx), ("never there", 10 ** 9, None, None),
                                      ("refused meanwhile", 10 ** 9, ("host", "sign-refused"), None)):
        asked, bad = [], []

        def cli(_, txid, __):
            asked.append(txid)
            if len(asked) <= 2 * late:                     # each look asks for the txid in both byte orders
                raise RuntimeError("No such mempool or blockchain transaction")
            return tx
        r = SimpleNamespace(rt=SimpleNamespace(cli=cli), funding="aa" * 32 if want else tx["txid"], refusal=lambda: refused, ok=lambda cond, what: bool(cond) or bad.append(what) or False)
        check(S.at_node(r) == want and (not refused or len(asked) == 2) and len(bad) == (0 if want else 1) and r.funding == tx["txid"], "the funding asked of the node, %s: %s" % (what, "taken" if want else "an end, a failed check, and nothing taken"))
    # every channel with its terms and its channel_ready at both ends, or no payment is tried
    for what, gone, want in (("all there", None, True), ("no terms at m2", ("m2", "chan-terms"), False), ("m3's not ready at the host", ("host", "chan-ready channel=chm3"), False)):
        bad, f = [], N.Factory.__new__(N.Factory)
        f.members = {n: SimpleNamespace(chan="ch" + n) for n in S.MEMBERS}
        said = {who: ["%s channel=ch%s x" % (w, n) for n in S.MEMBERS if who in ("host", n) for w in ("chan-terms", "chan-ready")] for who in ("host",) + S.MEMBERS}
        f.runs = lambda who, said=said, gone=gone: [Said(who + "-1", [x for x in said[who] if not (gone and who == gone[0] and x.startswith(gone[1]))])]
        f.check = lambda cond, what, bad=bad: bool(cond) or bad.append(what) or False
        check(bool(f.ready()) is want and len(bad) == (not want), "the channels asked before the first payment, %s: %s" % (what, "taken" if want else "the run ends, by name (%s)" % bad))
    # the host says its first signed commitment a moment after the channel is open
    for what, late, want in (("said at once", 0, 3), ("said a moment later", 4, 3), ("never said", 10 ** 9, 0)):
        bad, looks, f = [], [], P.Steps.__new__(P.Steps)
        f.members = {n: SimpleNamespace(chan=OC.name(*T.PLACE[n], True)) for n in S.MEMBERS}
        f.book, f.check = SimpleNamespace(funding={}), lambda cond, what: bool(cond) or bad.append(what) or False
        f.raw = lambda n: looks.append(n) or (T.Fake().raw(n) if looks.count(n) > late else None)
        clock, P.time = P.time, N.time
        try:
            f.identify()
        finally:
            P.time = clock
        check(len(f.book.funding) == want and len(bad) == 3 - want and all("signed no commitment" in b for b in bad),
              "each channel's output, the host's first commitment %s: %s" % (what, "taken" if want else "the run fails for it, by name"))


class Cut(P.Steps):
    """The run's own pay() over programs that end each payment as told: ends, [(state, failure code, sat m2 keeps or loses,
    the commitments the host signed for the payee meanwhile)]; number, the last one it had signed before."""

    def __init__(self, ends, number=6):
        self.number = number
        self.ends, self.bad, self.asked, self.fail_codes = list(ends), [], 0, {}
        self.book, self.true = T.book(), {"m1": 9000, "m2": 9000, "m3": 0}
        self.book.bal, self.book.given = dict(self.true), 18000
        self.host = SimpleNamespace(name="host", proc=None)
        self.members = {n: SimpleNamespace(name=n, proc=SimpleNamespace(send=lambda _: None)) for n in S.MEMBERS}
        self.check = lambda cond, what: bool(cond) or self.bad.append(what) or False

    def block(self):
        pass

    def stop(self, party):
        pass

    def again(self, name, extra=()):
        pass

    def linked(self, timeout=60):
        pass

    def killed(self, step, kill):
        pass

    def invoice(self, payee, sat, **_):
        self.asked += 1
        return self.asked.to_bytes(8, "big")

    def _call(self, proc, code, *args):
        return 0, (202, None), None

    def ended(self, payer, inv, timeout=60):
        state, code, off, *offers = self.ends.pop(0)
        self.number = self.number and self.number + sum(offers)
        self.fail_codes[inv[:8].hex()] = code
        if state == "done":
            self.true[payer], self.true["m3"] = self.true[payer] - self.book.cost(2600), self.true["m3"] + 2600
        self.true["m2"] += off
        return state

    def signed_numbers(self, n):
        return n == "m3" and self.number and (self.number, self.number)

    def check_money(self, step):
        return self.check(self.true == self.book.bal, "%s: the money %s, ledger %s" % (step, self.true, self.book.bal))


def cut_payment():
    """A payment the host's own restart cut may come back (payment.md PM-10 step 3): in that one place, with that one code,
    with nothing moved and nothing signed for the payee since, and the same amount asked anew is then done. Anywhere else a payment that is not done fails the run."""
    temp, done = P.F_TEMPORARY, ("done", None, 0)
    payer, host, payee = (k[3:] for k in P.KILLED)
    check((host[:2], payer[:2], payee[:2]) == (("host", "revoke"), ("m1", "add"), ("m1", "fulfill")), "the run kills the host, the payer and the payee")
    for what, kill, ends, asked in (("done", host, [done], 1), ("back with the code, then done", host, [("failed", temp, 0), done], 2)):
        f = Cut(ends)
        check(f.pay("m2", "m3", 2600, kill) and not f.bad and f.asked == asked and not f.ends and f.true["m3"] == 2600,
              "the host killed in between, the payment %s: taken, paid once (%s)" % (what, f.bad))
    for what, number, offers in (("offered, then refused by the payee", 6, 2), ("offered, and lost with no answer", 6, 1), ("no number of the payee's channel", None, 0)):
        f = Cut([("failed", temp, 0, offers), done], number)
        check(not f.pay("m2", "m3", 2600, host) and any("not yet offered" in b for b in f.bad) and len(f.ends) == 1,
              "planted, the host killed, back with the code, %s: the run fails for it (%s)" % (what, [b[:110] for b in f.bad[:1]]))
    for what, kill, ends in (("the host killed, back with another code", host, [("failed", 0x2002, 0), done]),
                             ("the host killed, back with no code", host, [("failed", None, 0), done]),
                             ("the host killed, back, and a satoshi gone", host, [("failed", temp, -1), done]),
                             ("the host killed, back, and back again when asked anew", host, [("failed", temp, 0), ("failed", temp, 0), done]),
                             ("the host killed, and it stays pending", host, [("pending", temp, 0), done]),
                             ("the host killed after another message", ("host", "add", "x"), [("failed", temp, 0), done]),
                             ("the payer killed, back with the code", payer, [("failed", temp, 0), done]),
                             ("the payee killed, back with the code", payee, [("failed", temp, 0), done]),
                             ("nobody killed, back with the code", None, [("failed", temp, 0), done])):
        f = Cut(ends)
        check(not f.pay("m2", "m3", 2600, kill) and f.bad and len(f.ends) == 1, "planted, %s: the run fails for it (%s)" % (what, [b[:110] for b in f.bad[:1]]))


class Shut(P.Steps):
    """The run's own invoice(), linked() and check_money() over programs of which some locked themselves: such a one answers
    no command, says nothing of its channel, and runs on."""

    def __init__(self, *shut):
        self.bad, self.gone, self.fail_codes, self.probe, self.hkey = [], set(), {}, b"", ""
        self.book, self.fake = T.run()
        lines = lambda n: ["%s idle-lock start after_s=900 div=1" % n] + ["%s idle-lock dropped how=idle late_ms=12" % n] * (n in shut)   # noqa: E731
        self.host = SimpleNamespace(name="host", proc=Said("host-1", lines("host")))
        self.members = {n: SimpleNamespace(name=n, chan="aa" * 8, proc=Said(n + "-1", lines(n))) for n in S.MEMBERS}
        self.shut, self.check = shut, lambda cond, what: bool(cond) or self.bad.append(what) or False

    def _call(self, proc, code, *args):
        return 0, None, None

    def view(self):
        v = self.fake.view()
        v.live.update({n: (None, v.live[n][1]) for n in self.shut if n in v.live})
        return v


def idle_lock():
    """Nobody touches the members' wallets, and a wallet left alone locks itself after 15 minutes (local-api.md 4.10)."""
    f = Shut()
    check(f.check_money("nobody locked") and not f.bad, "no wallet locked itself: the money is compared (%s)" % f.bad)
    f.members["m2"].proc.lines += ["m2 idle-lock dropped how=idle late_ms=1", "m2 idle-lock start after_s=900 div=1"]
    check(f.check_money("m2 unlocked again") and not f.bad, "nor is one that was unlocked again taken for locked (%s)" % f.bad)
    clock, P.time = P.time, N.time
    try:
        for what, ask in (("its invoice asked for", lambda f: f.invoice("m2", 100)), ("the money compared", lambda f: f.check_money("x")),
                          ("its channel waited for", lambda f: f.linked())):
            f = Shut("m2")
            check(not ask(f) and len(f.bad) == 1 and "m2's wallet is locked (idle)" in f.bad[0],
                  "planted, m2 locked itself, %s: the run says so, and nothing of a channel (%s)" % (what, [b[:110] for b in f.bad[:2]]))
    finally:
        P.time = clock

    asked, real = [], (PW.Api, N.D.member, getattr(PW, "no_idle_lock", None))

    def api(patch, get, session="s"):
        def call(method, path, body=None):
            asked.append((method, path, body))
            return patch if method == "PATCH" else get
        return lambda port: SimpleNamespace(session=session, call=call)
    never, still = {"wallet_lock_after_idle_s": None}, {"wallet_lock_after_idle_s": 900}
    try:
        for what, patch, get, session, want in (("taken and saved", (200, never), (200, never), "s", True), ("refused", (403, {"code": "x"}), (200, still), "s", False),
                                                ("said and not saved", (200, never), (200, still), "s", False), ("no answer", (200, None), (200, None), "s", False),
                                                ("no sign-in", (200, never), (200, never), None, False)):
            del asked[:]
            PW.Api = api(patch, get, session)
            check(PW.no_idle_lock(1)[0] is want, "the lock set to never, %s: %s" % (what, "taken" if want else "not taken"))
            if want:
                check(asked[0] == ("PATCH", "/settings/application", dict(never, confirm_wallet_lock_after_idle_s=None)),
                      "it is asked with its echo (%s)" % asked[:1])
        for good in (True, False):
            bad, given = [], []
            N.check = lambda cond, what: bool(cond) or bad.append(what) or False
            PW.no_idle_lock = lambda port: given.append(port) or (good, "made up")
            N.D.member = lambda w, n, args: Said(n)
            w = SimpleNamespace(work=os.path.abspath(sys.argv[1]), ports={n: "port-" + n for n in S.MEMBERS})
            r = N.Run.__new__(N.Run)
            r.w, r.ms, r.never, r.name, r.clock = w, {}, set(), "x", SimpleNamespace(add=lambda p: p, args=lambda: ())
            r.ok = lambda cond, what: N.check(cond, what)
            for n in S.MEMBERS + S.MEMBERS:
                r.start_member(n)
            check(given == ["port-" + n for n in S.MEMBERS] and len(bad) == (0 if good else 3),
                  "every member is told once, at its first start, never to lock itself%s (%s)" % ("" if good else "; planted, it does not take it: the run fails for it", bad[:1]))
        for what, get, want in (("never", (200, never), 0), ("15 minutes", (200, still), 3), ("nothing", (500, None), 3)):
            del bad[:]
            PW.Api = api(None, get)
            r = SimpleNamespace(w=w, ok=lambda cond, what: N.check(cond, what), all=lambda: [(n, Said(n, ["idle-lock start after_s=900 div=1"])) for n in ("host",) + S.MEMBERS])
            S.no_idle_lock(r)
            check(len(bad) == want, "after the restart each member's own API says %s: %s" % (what, "taken" if not want else "the run fails for it, once a member"))
            del bad[:]
            r.all = lambda: [("host", Said("host", ["idle-lock dropped how=idle late_ms=1"]))]
            S.no_idle_lock(r)
            check(len(bad) == want + 1 and "host's wallet has not locked itself" in bad[-1], "planted, the host's wallet locked itself as well: the run fails for that too")
    finally:
        PW.Api, N.D.member, PW.no_idle_lock = real


PARTS = {"steps": "program_solo_payments_dry", "stays": "program_solo_payments_dry_stays", "gone": "program_solo_payments_dry_gone"}


def main():
    part = sys.argv[2][7:] if len(sys.argv) == 3 and sys.argv[2].startswith("--part=") else None
    if len(sys.argv) > 2 and part not in PARTS:
        print("usage: solo_payments_dry.py WORK_DIR [--part=%s]" % " | --part=".join(PARTS))
        return 2
    steps, ends = part in (None, "steps"), {"steps": ()}.get(part, (part,) if part else ("stays", "gone"))
    work = os.path.abspath(sys.argv[1])
    os.makedirs(work, exist_ok=True)
    N.time = S.time = SimpleNamespace(time=lambda at=[0.0]: at.__setitem__(0, at[0] + 1) or at[0], sleep=lambda _: None)     # no wait is real here
    one, two = N.run_1_end, N.run_2_end
    if steps:
        first_steps()
        cut_payment()
        idle_lock()
    check(RD.steps(E, {"m1": 1, "m2": 2, "m3": 2}), "the run has a timetable")
    for label, end, wrong in (("1 right", one, {}), ("1 two steps a block late, with their anchors' children", one, {"late": 1}),
                              ("1 the host as late as it may be told to start", one, {"start": 28, "begins": 28}),
                              ("1 the host as early as a legal plan has it", one, {"start": 63, "begins": 63}),
                              ("1 a start at E - 37", one, {"start": 37, "begins": 37}),
                              ("1 the last commitments in a block at E - 2", one, {"start": 28, "begins": 5}), ("2 right", two, {})) if steps else ():
        bad = go(work, label, end, **wrong)
        check(not bad, "the run passes: %s (%s)" % (label, bad))
    for label, end, wrong, words in (
            ("m1 counts to an end 5 blocks early, the host gone", two, {"counts": ("m", "m1")}, "m1 counts m1's channel to the end date"),
            ("m2 does, the host gone", two, {"counts": ("m", "m2")}, "m2 counts m2's channel to the end date"),
            ("m3 does, the host gone", two, {"counts": ("m", "m3")}, "m3 counts m3's channel to the end date"),
            ("the host does for m3, and goes", two, {"counts": ("h", "m3")}, "the host counts m3's channel to the end date"),
            ("m1 saved an end 5 blocks early, the host gone", two, {"saved": "m1"}, "every party saved the same end date"),
            ("m3 did, the host gone", two, {"saved": "m3"}, "every party saved the same end date"),
            ("m1 counts to an end 5 blocks early, the host there", one, {"counts": ("m", "m1")}, "m1 counts m1's channel to the end date"),
            ("a host that may start at E - 64", one, {"start": 64}, "before E - 64"),
            ("a host that starts before the date in its notice", one, {"begins": 50}, "nothing spends the funding"),
            ("commitments in a block at E - 1", one, {"start": 28, "begins": 4}, "confirmed in time"),
            ("m1's own money at a stranger's key from the start, in its own view", one, {"alien": [("m1", "member")]},
             "no words of the run give: the member's key delayed"),
            ("the same in both programs' views", one, {"alien": [("m1", "member"), ("m1", "host")]},
             "no words of the run give: the member's key delayed"),
            ("the same with the host gone", two, {"alien": [("m1", "member"), ("m1", "host")]},
             "no words of the run give: the member's key delayed"),
            ("m2's older state sent by m2 itself and never mined", one, {"member_sent": 1}, "m2 sent at most tree steps"),
            ("m2's older state sent by the host before it went", two, {"gone_sent": 1}, "before it went the host sent the funding"),
            ("a distribution that pays one member's share to a stranger", two, {"unpaid": 1}, "every satoshi"),
            ("a member given an address by a call that is a host's alone", one, {"address": 1}, "POST /wallet/address is refused"),
            ("payments that stop a block early", one, {"early": 1}, "still pays"),
            ("a payer that is not stopped in time", one, {"late_stop": "m2"}, "m2 pays m3: refused"),
            ("a host that is not stopped in time", one, {"late_stop": "host"}, "the host pays"),
            ("m2's older state on the chain", one, {"older": 1}, "no older one"),
            ("m2's older state sent as a package and never mined", one, {"older_sent": 1}, "the host sent the funding"),
            ("a host that says nothing of what it sent", one, {"silent": 1}, "the host sent the funding"),
            ("m1's coin pays for the host's exit", one, {"foreign": 1}, "every satoshi"),
            ("a member's own commitment with a bad signature, from the start", one, {"unsigned": 1}, "no words of the run give: the signature"),
            ("the same after the last comparison", one, {"unsigned_late": 1}, "could have left alone"),
            ("a member's wallet that shows nothing", one, {"api": 1}, "MEMBER-WALLET-API m1"),
            ("a member's wallet that shows nothing, the host gone", two, {"api": 1}, "MEMBER-WALLET-API m3"),
            ("a member's wallet that does not find its coin", one, {"blind": 1}, "m1's wallet finds the coin"),
            ("a coin that m2's words cannot spend", one, {"stuck": "m2"}, "m2's words alone"),
            ("the locked member sends nothing", two, {"idle": "m2"}, "the locked one too"),
            ("a member that sends a commitment as well", two, {"more": 1}, "m3 sent the distribution and nothing else")):
        if ("gone" if end is two else "stays") not in ends:
            continue
        bad = go(work, "planted " + label, end, **wrong)
        check(any(words in b for b in bad), "planted, %s: the run fails for it (%s)" % (label, [b[:110] for b in bad[:2]]))
        if end is two and ("counts" in wrong or "saved" in wrong):
            check(len(bad) == 1, "and for that alone: nothing later in run 2 would have noticed")
        if "api" in wrong:
            check(len(bad) == 3 and all("MEMBER-WALLET-API" in b for b in bad), "and for that alone, once a member")
    return check.result(PARTS[part or "steps"], work)


if __name__ == "__main__":
    sys.exit(main())
