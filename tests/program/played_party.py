#!/usr/bin/env python3
"""A played party of the signet payment run's tests (signet_pay_test.py): it stands where gazpacho-test stands in a solo
factory's life, until a build funds one. Test side only, standard library only.

    gazpacho-test (a script that runs this file) --data-dir DIR --role host|member --name NAME ... as the driver starts it

It proves nothing about the real program: it prints the lines and answers the commands tools/signet_pay.py reads, in the
real program's own words (program/, core/node/; what the real one says is held to those by the run on regtest,
solo_payments_regtest.py). What is real in it is the money: real transactions on a real node, signed with the keys of
BIP 39's public test phrases (pay_wallet.py), so a run that funds, pays or ends twice, or loses a satoshi, shows on the chain.

The four share one file beside their folders (played.db); each keeps its own journal in its own folder, as the lines
--test-dump-journal prints, written before it answers. The factory: the funding, a root with m1's channel, a node with
m2's and m3's, each channel's latest commitment by the host, or the distribution at the end date by the members.
What was saved and is not on the chain is sent again at every look, as the real programs do.

Plants, by a file of that name beside the folders: no-funding (the real program's refusal of today), lose-a-sat (the
host's commitments pay m1 a satoshi less), expire-once (the first invoice has expired when it is to be paid),
deaf-at-the-end (the host publishes nothing), slow-payment (m1's first is under way for 25 s), unbound-NAME (the line NAME's
program says at a start instead of taking up a channel that has held a payment; CHANNEL stands for its name)."""
import hashlib
import json
import os
import sqlite3
import sys
import threading
import time
import urllib.error
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
USAGE = "usage: gazpacho-test --data-dir DIR --role host|member --test-commands --test-host-recovery --test-dump-journal\n"
REC_WORDS, REC_PROPOSAL, REC_PAYOUT, REC_CHANNEL, REC_PAYMENT = 0x000d0004, 0x00020004, 0x0001001e, 0x00050006, 0x00060004
OPENED, READY, SIGNING, FUNDED, ACTIVE, CANCELLED, FAILED = range(1, 8)
STALE_S = 5


def arg(name, default=None):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default


def args(name):
    return [sys.argv[i + 1] for i, a in enumerate(sys.argv) if a == name]


def say(line):
    try:
        print(line, flush=True)
    except BrokenPipeError:
        pass                                          # its driver is gone: it runs on, as the real program does (program/main.c)


def get(path, data=None):
    """(status, body) from the first server that answers, or None."""
    for url in args("--chain-url"):
        try:
            with urllib.request.urlopen(urllib.request.Request(url + path, data=data), timeout=10) as r:
                return r.status, r.read().decode()
        except urllib.error.HTTPError as e:
            return e.code, e.read().decode(errors="replace")
        except OSError:
            continue
    return None


class Gone(Exception):
    """No server answers."""


def ask(path):
    r = get(path)
    if r is None:
        raise Gone(path)
    return r


class Db:
    def __init__(self, folder):
        self.c = sqlite3.connect(os.path.join(folder, "played.db"), timeout=60, isolation_level=None)
        self.c.execute("create table if not exists kv(k text primary key, v text)")
        self.c.execute("create table if not exists inv(ref text primary key, payee text, sat int, hex text)")
        self.c.execute("create table if not exists pay(ref text primary key, payer text, payee text, sat int, state text, tip int, at real)")

    def get(self, k, d=None):
        r = self.c.execute("select v from kv where k=?", (k,)).fetchone()
        return json.loads(r[0]) if r else d

    def put(self, k, v):
        self.c.execute("insert or replace into kv values(?,?)", (k, json.dumps(v)))

    def once(self, k, v):
        """True for the one caller whose value was taken."""
        return self.c.execute("insert or ignore into kv values(?,?)", (k, json.dumps(v))).rowcount == 1

    def all(self):
        """Nobody else writes until the block ends."""
        db = self.c

        class T:
            def __enter__(self):
                db.execute("begin immediate")

            def __exit__(self, kind, *_):
                db.execute("rollback" if kind else "commit")
        return T()


class Party:
    def __init__(self):
        import own_commit as OC
        import pay_ledger as L
        import pay_ledger_test as T
        import run_dates as RD
        import solo_factory_regtest as S
        from gzp_harness import tlv
        from lobby import parse_tlv
        self.OC, self.L, self.T, self.RD, self.S, self.tlv, self.parse = OC, L, T, RD, S, tlv, parse_tlv
        self.R = OC.R
        self.dir, self.name = arg("--data-dir"), arg("--name")
        self.host, self.base = arg("--role") == "host", os.path.dirname(os.path.abspath(self.dir))
        self.db, self.hkey = Db(self.base), T.PW.Words("regtest").host_key()
        self.tip, self.shown, self.coins, self.at = None, {}, None, 0
        self.R_cache = {}

    def planted(self, what):
        return os.path.exists(os.path.join(self.base, what))

    # ---- keys and transactions

    def key(self, label):
        """(secret, script) of an output only the played factory has: no tweak, no script path."""
        d = int.from_bytes(hashlib.sha256(b"played/" + label.encode()).digest(), "big") % self.R.N
        return d, "5120" + self.R.xonly(self.R.pub(d)).hex()

    def coin_key(self):
        KR, T = self.T.PW.KR, self.T
        d = KR.derive(T.PW._seed("host"), [86 | KR.HARD, 1 | KR.HARD, KR.HARD, 0, 0])
        q = self.R.pub(d)
        d = d if q[1] % 2 == 0 else self.R.N - d
        return (d + int.from_bytes(self.R.tagged("TapTweak", self.R.xonly(q)), "big")) % self.R.N

    def signed(self, spend, seq, outs, secret, of, locktime=0, version=3):
        """A transaction of one input, signed: spend (txid, vout), of (its sat, its script)."""
        tx = {"version": version, "locktime": locktime, "ins": [(bytes.fromhex(spend[0])[::-1], spend[1], seq, [bytes(64)])],
              "outs": [(v, bytes.fromhex(s)) for v, s in outs]}
        sig = self.R.schnorr_sign(self.R.sighash(tx, [(of[0], bytes.fromhex(of[1]))], 0, 0), secret, bytes(32))
        tx["ins"] = [tx["ins"][0][:3] + ([sig],)]
        return self.R.tx_ser(tx).hex()

    def txid(self, raw):
        return self.L.CL.parse_tx(bytes.fromhex(raw))["txid"]

    def build(self, coin, sat):
        """The factory on this coin: the funding, the tree and the members' distribution, all signed before the first is sent."""
        S, T, t = self.S, self.T, self.terms()
        fund_sat = S.FUNDING_SAT
        fk, fs = self.key("funding")
        nk, ns = self.key("node")
        for fee in (0, None):
            fee = fee if fee is not None else (self.L.CL.parse_tx(bytes.fromhex(raw))["vsize"] * 100 + 999) // 1000
            raw = self.signed(coin, 0xfffffffd, [(fund_sat, fs), (sat - fund_sat - fee, T.PW.scripts("host", 1)[1])], self.coin_key(),
                              (sat, T.PW.scripts("host")[0]), version=2)
        fund = self.txid(raw)
        anchor = (S.ANCHOR_SAT, self.L.P2A)
        root = self.signed((fund, 0), 1, [(S.CAPACITY, T.CHANNEL["m1"]), (T.NODE_SAT, ns), anchor], fk, (fund_sat, fs))
        node = self.signed((self.txid(root), 1), 1, [(S.CAPACITY, T.CHANNEL["m2"]), (S.CAPACITY, T.CHANNEL["m3"]), anchor], nk, (T.NODE_SAT, ns))
        end = self.tip + self.RD.FUNDING_WITHIN + t["life"] + 28
        share, more = divmod(fund_sat - S.ANCHOR_SAT - S.DISTRIBUTION_FEE, 3)
        outs = [(share + (more if n == "m1" else 0), T.SCRIPT[n]) for n in T.NAMES] + [anchor]
        dist = self.signed((fund, 0), 0xfffffffe, outs, fk, (fund_sat, fs), locktime=end)
        return {"funding": raw, "root": root, "node": node, "distribution": dist, "end": end,
                "place": {"m1": [self.txid(root), 0], "m2": [self.txid(node), 0], "m3": [self.txid(node), 1]}}

    def terms(self):
        t = self.db.get("lobby")
        outer, cur = dict(self.parse(bytes.fromhex(t["outer"]))), dict(self.parse(bytes.fromhex(t["current"])))
        n = lambda b: int.from_bytes(b, "big")  # noqa: E731
        return {"life": n(outer[26]) + n(outer[28]), "base": n(cur[66]), "ppm": n(cur[68]), "scope": t["scope"]}

    def factory(self):
        f = self.db.get("factory")
        if f:
            self.T.PLACE.update({n: tuple(at) for n, at in f["place"].items()})
        return f

    def balances(self):
        return self.db.get("balances") or {n: 0 for n in self.T.NAMES}

    def own(self, n, side, balance):
        k = (n, side, balance)
        if k not in self.R_cache:
            self.R_cache[k] = self.T.own(n, side, balance)
        return self.R_cache[k]

    def commitment(self, n, balance):
        if self.planted("lose-a-sat") and n == "m1" and balance:
            return self.own(n, 0, balance - 1).hex
        return self.own(n, 0, balance).hex

    def chan(self, n):
        return self.OC.name(*self.T.PLACE[n], True)

    def mine(self):
        return self.T.NAMES if self.host else [self.name]

    # ---- the journal

    def journal(self):
        out = []

        def rec(kind, *fields):
            out.append("journal-record inc=1 seq=1 type=0x%08x len=0 hex=%s" % (kind, self.tlv(*fields).hex()))
        if os.path.exists(os.path.join(self.dir, "words-checked")):
            rec(REC_WORDS, (2, bytes(8)))
        f = self.factory()
        if f:
            scope = bytes.fromhex(f["scope"])
            body = self.tlv((24, f["end"].to_bytes(4, "big")), (54, b"\x01"), (64, b"".join(bytes.fromhex(self.T.SCRIPT[n]) for n in self.T.NAMES)),
                            (201, bytes(250)))
            rec(REC_PROPOSAL, (4, bytes(6) + scope + body))
            if not self.host:
                rec(REC_PAYOUT, (2, scope), (6, bytes.fromhex(self.T.SCRIPT[self.name])))
            for n in self.mine():
                b, side = self.balances()[n], 0 if self.host else 1
                o, s = self.own(n, side, b), self.OC.Saved()
                s.role, s.own_n, s.own_state = side, o.n, self.T.saved(n, side, b)
                s.own_sig[:] = o.tx["ins"][0][3][0]
                s.my_pt[0].used, s.my_pt[0].n = 1, o.n
                s.my_pt[0].secret[:] = self.T.HOST_SECRET.to_bytes(32, "big")
                ident = self.OC.channel_id(*self.T.PLACE[n])
                rec(REC_CHANNEL, (2, bytes.fromhex(ident)), (6, bytes(s)))
                out.append("journal-chan type=0x%08x channel=%s flags=0x0 own_n=%d member_balance=%d" % (REC_CHANNEL, ident[:16], o.n, b))
        out.append("journal-pay type=0x%08x" % REC_PAYMENT)
        for ref, state in self.db.c.execute("select ref, state from pay where payer=?", (self.name,)):
            out.append("journal-pay-out hash=%s state=%d fail_code=0" % (ref, {"pending": 1, "done": 2, "failed": 3}[state]))
        text = "\n".join(["journal-batch inc=1 seq=1 records=%d" % len(out)] + out) + "\n"
        if text != self.shown.get("journal"):
            path = os.path.join(self.dir, "journal.gzj")
            with open(path + ".tmp", "w") as g:
                g.write(text)
            os.replace(path + ".tmp", path)
            self.shown["journal"] = text

    # ---- what it is told

    def here(self, who):
        return time.time() - self.db.get("seen-" + who, 0) < STALE_S

    def answer(self, status, why=None):
        self.journal()
        if why:
            say("node-log pay-refused reason=%s" % why)
        say("command-result id=1 status=%d%s" % (status, " error=%s" % why if why else ""))

    def told(self, line):
        code, body = int(line.split()[1], 16), dict(self.parse(bytes.fromhex(line.split()[2]))) if len(line.split()) > 2 else {}
        num = lambda k: int.from_bytes(body[k], "big")  # noqa: E731
        f = self.factory()
        if code == 0x0101:
            self.open(body)
        elif code == 0x0102:
            lob = self.db.get("lobby")
            if lob is None or lob["scope"] != body[12].hex():
                return self.answer(404)
            self.db.once("join-%s-%s" % (lob["scope"], self.name), 1)
            say("slot-opened scope=%s serial=1 role=member" % lob["scope"][:8])
            self.answer(202)
        elif code == 0x0601:
            self.invoice(num(12), num(14), f)
        elif code in (0x0602, 0x7e98):
            inv = body[12] if code == 0x0602 else body[14]
            row = self.db.c.execute("select payee from inv where ref=?", (inv[:8].hex(),)).fetchone()
            if code == 0x7e98 and row and body[12].hex() != self.OC.channel_id(*self.T.PLACE[row[0]]):
                return self.answer(404)               # the host's order names the payee's channel, by its whole id
            self.pay(inv, f)
        elif code == 0x7e93:
            n = next((n for n in self.mine() if f and self.OC.channel_id(*self.T.PLACE[n]) == body[12].hex()), None)
            if n is None:
                return self.answer(404)
            b = self.balances()[n]
            ids = [self.txid(self.commitment(n, b)), self.own(n, 1, b).txid]
            say("node-log chan-status channel=%s member_balance=%d own_txid=%s other_txid=%s" % ((self.chan(n), b) + tuple(ids if self.host else ids[::-1])))
            self.answer(200)
        else:
            self.answer(400)

    def open(self, body):
        old = self.db.get("lobby")
        if old and old["state"] in (OPENED, READY, SIGNING, FUNDED, ACTIVE):
            return self.answer(409, "slot_taken")
        if self.coins is None or self.coins[0] != 1:
            return self.answer(409, "coins_unknown")
        outer = body[12]
        import lobby
        scope = lobby.th("gazpacho/terms/outer", outer).hex()
        self.db.put("lobby", {"scope": scope, "outer": outer.hex(), "current": body[14].hex(), "state": OPENED})
        say("slot-opened scope=%s serial=1 role=host" % scope[:8])
        self.answer(201)

    def invoice(self, sat, expires, f):
        if not f or self.db.get("lobby")["state"] != ACTIVE:
            return self.answer(409, "not_live")
        if not self.here("host"):
            return self.answer(409, "host_offline")
        if self.balances()[self.name] + sat > 10000:
            return self.answer(409, "above_receivable")
        t, h = self.terms(), os.urandom(32)
        inv = h + bytes(33) + (sat * 1000).to_bytes(8, "big") + self.RD.invoice_c(self.RD.DEPTH[self.name]).to_bytes(4, "big") + bytes(8) + \
            self.T.point("node " + self.name) + bytes.fromhex(self.hkey) + bytes(8) + t["base"].to_bytes(4, "big") + t["ppm"].to_bytes(4, "big")
        inv += bytes(171 - len(inv))
        self.db.c.execute("insert into inv values(?,?,?,?)", (h[:8].hex(), self.name, sat, inv.hex()))
        say("node-log pay-test-invoice decoded=%s" % inv.hex())
        self.answer(201)

    def pay(self, inv, f):
        ref, depth = inv[:8].hex(), self.RD.DEPTH
        row = self.db.c.execute("select payee, sat from inv where ref=?", (ref,)).fetchone()
        if not f or not row:
            return self.answer(409, "not_live")
        payee, sat = row
        if self.planted("expire-once") and self.db.once("expired", 1):
            return self.answer(409, "expired")
        if self.db.c.execute("select 1 from pay where ref=? and payer=?", (ref, self.name)).fetchone():
            return self.answer(409, "already_paid")
        if not self.host and not self.here("host"):
            return self.answer(409, "host_offline")
        if self.tip > self.RD.last_pay(f["end"], depth.get(self.name), depth[payee], self.host):
            return self.answer(409, "too_close_to_end")
        if not self.host and self.balances()[self.name] < self.cost(sat):
            return self.answer(409, "not_enough_balance")
        self.db.c.execute("insert into pay values(?,?,?,?,?,?,?)", (ref, self.name, payee, sat, "pending", self.tip, time.time()))
        self.answer(202)

    def cost(self, sat):
        t = self.terms()
        return sat + (t["base"] + sat * 1000 * t["ppm"] // 1000000 + 999) // 1000

    # ---- what it does by itself

    def settle(self):
        """The host's part of every payment: it ends once the payee and the payer are there, or fails at its expiry."""
        for ref, payer, payee, sat, tip, at in self.db.c.execute("select ref, payer, payee, sat, tip, at from pay where state='pending'").fetchall():
            if self.here(payee) and self.here(payer) and time.time() - at > (25 if sat == 2300 and payer == "m1" and self.planted("slow-payment") else 0.4):
                with self.db.all():
                    b = self.balances()
                    b[payee] += sat
                    if payer != "host":
                        b[payer] -= self.cost(sat)
                    self.db.put("balances", b)
                    self.db.c.execute("update pay set state='done' where ref=?", (ref,))
            elif self.tip > tip + self.RD.invoice_c(self.RD.DEPTH[payee]):
                self.db.c.execute("update pay set state='failed' where ref=?", (ref,))

    def depth(self, txid):
        st, body = ask("/tx/%s/status" % txid)
        j = json.loads(body) if st == 200 else {}
        return self.tip - j["block_height"] + 1 if j.get("confirmed") else 0

    def send(self, raw):
        """Sent at every look until it is in a block: a node that knows it still may have dropped it."""
        if not self.depth(self.txid(raw)):
            r = get("/tx", raw.encode())
            if r and r[0] == 200 and self.txid(raw) not in self.shown:
                self.shown[self.txid(raw)] = True
                say("broadcast-queued id=1 txid=%s" % self.txid(raw))
            elif r and r[0] != 200 and "already" not in r[1]:
                say("node-log broadcast-answer %s" % r[1][:200].replace("\n", " "))

    def spender(self, at):
        st, body = ask("/tx/%s/outspend/%d" % tuple(at))
        j = json.loads(body) if st == 200 else {}
        return j.get("txid") if j.get("spent") else None

    def lobby(self):
        """The host's round: everybody joined and here, then signed; the factory is saved before its funding is sent."""
        lob = self.db.get("lobby")
        if not lob or lob["state"] > ACTIVE:
            return
        st = lob["state"]
        if st in (OPENED, READY, SIGNING):
            if st == SIGNING and not self.shown.get("round"):
                st = CANCELLED                         # it was started again inside the round: nothing was sent
            elif all(self.db.get("join-%s-%s" % (lob["scope"], n)) and self.here(n) for n in self.T.NAMES):
                self.shown["round"] = self.shown.get("round", 0) + 1
                st = SIGNING if self.shown["round"] < 4 else FUNDED
                if st == FUNDED and self.planted("no-funding"):
                    say("node-log exit-plan-refused-tree scope=%s" % lob["scope"][:8])
                    st = FAILED
                elif st == FUNDED:
                    txid, vout, sat = self.coins[2]
                    self.db.put("factory", dict(self.build((txid, vout), sat), scope=lob["scope"]))
        elif st == FUNDED and self.depth(self.txid(self.factory()["funding"])) >= 3:
            st = ACTIVE
        if st != lob["state"]:
            self.db.put("lobby", dict(lob, state=st))

    def end(self, f):
        """The host: the tree and the latest commitments, a step once the last is in a block. A member: the distribution."""
        fund = self.txid(f["funding"])
        if not self.host:
            if self.tip >= f["end"] and self.spender((fund, 0)) in (None, self.txid(f["distribution"])):
                self.send(f["distribution"])
            return
        self.send(f["funding"])
        if self.planted("deaf-at-the-end") or self.tip < f["end"] - 45 or not self.depth(fund) or self.spender((fund, 0)) == self.txid(f["distribution"]):
            return
        last = self.db.get("last")
        if last is None:
            last = {n: self.commitment(n, b) for n, b in self.balances().items()}
            self.db.once("last", last)
            last = self.db.get("last")
        for raw, parent in ((f["root"], fund), (f["node"], self.txid(f["root"]))) + tuple((last[n], self.T.PLACE[n][0]) for n in self.T.NAMES):
            if self.depth(parent):
                self.send(raw)

    def wallet(self):
        script = bytes.fromhex(self.T.PW.scripts("host")[0] if self.host else self.T.SCRIPT[self.name])
        st, body = ask("/scripthash/%s/utxo" % hashlib.sha256(script).hexdigest())
        us = [u for u in json.loads(body) if u["status"]["confirmed"]] if st == 200 else []
        self.coins = len(us), sum(u["value"] for u in us), (us[0]["txid"], us[0]["vout"], us[0]["value"]) if us else None
        say("wallet-coins count=%d total_sat=%d lookups-failed=0" % self.coins[:2])

    def tick(self):
        """One look: what it says of itself, and the chain when it is time."""
        self.db.put("seen-" + self.name, time.time())
        if time.time() - self.at >= 0.5:
            self.at = time.time()
            tip = int(ask("/blocks/tip/height")[1])
            if tip != self.tip:
                self.tip = tip
                say("node-log chain-tip height=%d" % tip)
                self.wallet()
            if self.host:
                self.lobby()
                self.settle()
            f = self.factory()
            if f:
                self.end(f)
        lob = self.db.get("lobby")
        if lob and (self.host or self.db.get("join-%s-%s" % (lob["scope"], self.name))) and self.shown.get("lobby") != (lob["scope"], lob["state"]):
            self.shown["lobby"] = lob["scope"], lob["state"]
            self.journal()
            say("lobby scope=%s role=%s state=%d" % (lob["scope"][:8], "host" if self.host else "member", lob["state"]))
        self.journal()

    def run(self):
        # as the real one: no start while its first question is answered by none
        if get("/blocks/tip/height") is None:
            say("gazpacho: no chain source could be checked: unreachable")
            return 1
        f = self.factory()
        self.journal()
        say("ready incarnation=1")
        if self.host:
            say("host key=%s" % self.hkey)
        for n in self.mine() if f else ():
            line = self.not_bound(n)
            if line:
                say("node-log " + line)
                continue
            self.terms_line(n, f["end"])
            say("node-log chan-resumed channel=%s own_n=%d other_n=%d" % (self.chan(n), self.T.N_OWN, self.T.N_OWN))
        lines, cv = [], threading.Condition()

        def read():
            for line in sys.stdin:
                with cv:
                    lines.append(line)
                    cv.notify()
        threading.Thread(target=read, daemon=True).start()
        while True:
            try:
                self.tick()
            except (Gone, ValueError) as e:
                say("node-log chain-wait %s" % type(e).__name__)
            with cv:
                if not lines:
                    cv.wait(0.15)
                now, lines[:] = list(lines), []
            for line in now:
                if line.startswith("cmd "):
                    self.told(line)

    def not_bound(self, n):
        """Planted: what the real one says at a start of a channel it does not bind, once that channel has held a payment."""
        path = os.path.join(self.base, "unbound-" + self.name)
        if not os.path.exists(path) or not self.db.c.execute("select 1 from pay where payer=? or payee=?", (n, n)).fetchone():
            return None
        with open(path) as f:
            return f.read().strip().replace("CHANNEL", self.chan(n))

    def terms_line(self, n, end):
        d = self.RD.DEPTH[n]
        stop = (self.RD.host_stop if self.host else self.RD.own_stop)(end, d)
        say("node-log chan-terms channel=%s d=%d end=%d amount=%d rate=100 min_expiry_delta=34 stop=%d force_by=%d" % (
            self.chan(n), d, end, self.S.CAPACITY, stop, self.RD.force_by(end, d)))


def address(script):
    """A P2TR script's regtest address (BIP 350)."""
    abc, hrp, prog = "qpzry9x8gf2tvdw0s3jn54khce6mua7l", "bcrt", bytes.fromhex(script)[2:]
    n, bits = int.from_bytes(prog, "big") << 4, 260
    data = [1] + [(n >> (bits - 5 * (i + 1))) & 31 for i in range(bits // 5)]
    chk = 1
    for v in [ord(c) >> 5 for c in hrp] + [0] + [ord(c) & 31 for c in hrp] + data + [0] * 6:
        top, chk = chk >> 25, (chk & 0x1ffffff) << 5 ^ v
        for i, g in enumerate((0x3b6a57b2, 0x26508e6d, 0x1ea119fa, 0x3d4233dd, 0x2a1462b3)):
            chk ^= g if top >> i & 1 else 0
    chk ^= 0x2bc830a3
    return hrp + "1" + "".join(abc[d] for d in data + [chk >> 5 * (5 - i) & 31 for i in range(6)])


def main():
    if "--help" in sys.argv:
        sys.stdout.write(USAGE)
        return 0
    if "--test-dump-journal" in sys.argv:
        path = os.path.join(arg("--data-dir"), "journal.gzj")
        if os.path.exists(path):
            with open(path) as f:
                sys.stdout.write(f.read())
        elif os.path.exists(os.path.join(arg("--data-dir"), "words-checked")):
            print("journal-batch inc=1 seq=1 records=1\njournal-record inc=1 seq=1 type=0x%08x len=0 hex=" % REC_WORDS)
        return 0
    sys.path.insert(0, HERE)
    if "--check-chain" in sys.argv:
        import pay_wallet
        print("first-address=%s" % address(pay_wallet.scripts("host")[0]))
        return 0
    return Party().run()


if __name__ == "__main__":
    sys.exit(main())
