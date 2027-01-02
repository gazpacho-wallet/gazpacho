#!/usr/bin/env python3
"""CYC-6b: the classic replacement-cycling attack on the HOST's HTLC-timeout, on a real Bitcoin Core
regtest node, and the host's own defence (core/exit/exit_hostpath.c, REPLACEMENT-CYCLING.md 6.2
and 7.3, PR #333). Built on tentative owner decisions (2026-12-07); to be compared with the owner's
final answers. THE KEYS ARE TEST KEYS; regtest only.

CI ONLY: written on a server without bitcoind and never run there (#260's rework); its figures
are the re-measurement 9 of REPLACEMENT-CYCLING.md asks for, owed to the first CI run.

The router path after the host's commitment confirmed (the D window passed): the payment output
the host forwarded to a member, and the host's HTLC-timeout on it. The output's script stands in
for the channel's (no keys: the run is about relay and fees, not about signatures):

    OP_IF OP_SHA256 <H> OP_EQUAL OP_ELSE <h> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_1 OP_ENDIF

The HTLC-timeout is version 3, lock time h, no fee of its own, a keyed anchor of 330 sat to the
host's wallet (A_h: nobody else can take its child slot) and the rest to the host. The host's
wallet child on that anchor is what hostpath_regtest (gz_xh_*) asks for, at every tip and at once
on a conflict, each a fresh txid.

The attacker (the payee member colluding with the payer) holds the secret. Before every block it
replaces the HTLC-timeout package with its claim (the secret, plus a coin of its own, paying more
than the host's package), then double-spends that coin: the claim is evicted and the payment
output is free again, unspent. The host re-pushes the HTLC-timeout at once when the claim
vanishes (7.3), so the attacker cycles again, up to three times a block, until the HTLC-timeout
stays out (the host's eviction push and its re-push are each once a tip). Its spend is the
double-spends that are mined. It stops once it has spent the stake (theft costs more than it
takes) or the deadline passes. The operator's fee cap and ceiling are the stake in both runs.

  CLIMB   the operator's budget 25% / 90% of the stake (100,000): the host's child doubles per
          block lost; the attacker spends more than the stake before the deadline and stops; the
          HTLC-timeout confirms before the deadline; the host's fees inside the late budget, the
          core's paid equal to the chain's; the secret seen in the first conflict, settled once;
          every conflict counted, and each that vanished counted as suspected (two servers are
          simulated: this node is the only one); every push a fresh txid.
  PLAIN   no climb (shares 0, the ceiling the stake): the host's child bids the estimate every
          block, never more (its eviction push and re-push at most two increments above); the attacker
          stalls the HTLC-timeout past the deadline for less than the stake; PAST is alerted (a
          chain fact); the secret is still seen at the first conflict (the host settles upstream
          with it: the defence that does not depend on fees).

usage: hostpath_regtest.py HOSTPATH_REGTEST WORKDIR
Exit 77 (skipped) without GZ_BITCOIN_BIN.
"""
import base64
import hashlib
import http.client
import json
import math
import os
import shutil
import socket
import subprocess
import sys
import time

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "program"))
from mine_blocks import mine_blocks  # noqa: E402

MARKET = 150              # sat/kvB: the busy miner's -blockmintxfee, 0.15 sat/vB
EST = 180                 # the host's estimate, a little above the market: its child (two P2TR
                          # inputs, the anchor keyed) is a few vB over the 153 the core sizes on
STAKE = 100000            # the payment the host forwarded: what it loses
WINDOW = 34               # the deadline, blocks after the HTLC-timeout's lock time
HOST_COIN = 1000000

def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


class Node:
    def __init__(self, bindir, datadir):
        self.datadir, self.port = datadir, free_port()
        os.makedirs(datadir, exist_ok=True)
        subprocess.run([os.path.join(bindir, "bitcoind"), "-regtest", "-datadir=" + datadir, "-daemonwait",
                        "-listen=0", "-connect=0", "-dnsseed=0", "-rpcbind=127.0.0.1", "-rpcallowip=127.0.0.1",
                        f"-rpcport={self.port}", "-minrelaytxfee=0.000001", "-fallbackfee=0.0001",
                        f"-blockmintxfee={MARKET / 1e8:.8f}", "-printtoconsole=0", "-txindex=1"], check=True)
        self.cookie = os.path.join(datadir, "regtest", ".cookie")
        for _ in range(100):
            if os.path.exists(self.cookie):
                break
            time.sleep(0.1)

    def rpc(self, method, *params, wallet=None):
        with open(self.cookie) as f:
            auth = base64.b64encode(f.read().strip().encode()).decode()
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=120)
        c.request("POST", "/wallet/" + wallet if wallet else "/",
                  json.dumps({"jsonrpc": "1.0", "id": 1, "method": method, "params": list(params)}),
                  {"Authorization": "Basic " + auth, "Content-Type": "application/json"})
        r = json.loads(c.getresponse().read())
        c.close()
        if r.get("error"):
            raise RuntimeError(f"{method}: {r['error']}")
        return r["result"]

    def stop(self):
        try:
            self.rpc("stop")
        except Exception:
            pass
        for _ in range(300):
            if not os.path.exists(os.path.join(self.datadir, "regtest", "bitcoind.pid")):
                return
            time.sleep(0.1)


def sats(v):
    return round(v * 1e8)


def btc(s):
    return f"{s / 1e8:.8f}"


def le(v, n):
    return v.to_bytes(n, "little")


def varint(n):
    return bytes([n]) if n < 0xfd else b"\xfd" + le(n, 2)


def ser_tx(version, ins, outs, locktime=0):
    """ins: (txid display hex, vout, nSequence); outs: (sat, script hex). No witness."""
    b = le(version, 4) + varint(len(ins))
    for txid, vout, seq in ins:
        b += bytes.fromhex(txid)[::-1] + le(vout, 4) + b"\x00" + le(seq, 4)
    b += varint(len(outs))
    for v, s in outs:
        sb = bytes.fromhex(s)
        b += le(v, 8) + varint(len(sb)) + sb
    return (b + le(locktime, 4)).hex()


def check(cond, what):
    if not cond:
        sys.exit("FAIL: " + what)
    print("ok:", what, flush=True)



def ser_wtx(version, ins, outs, locktime, witnesses):
    """As ser_tx, with a witness per input (a list of byte strings; [] none)."""
    b = le(version, 4) + b"\x00\x01" + varint(len(ins))
    for txid, vout, seq in ins:
        b += bytes.fromhex(txid)[::-1] + le(vout, 4) + b"\x00" + le(seq, 4)
    b += varint(len(outs))
    for v, s in outs:
        sb = bytes.fromhex(s)
        b += le(v, 8) + varint(len(sb)) + sb
    for w in witnesses:
        b += varint(len(w))
        for item in w:
            b += varint(len(item)) + item
    return (b + le(locktime, 4)).hex()


def scriptnum(n):
    out = b""
    while n:
        out += bytes([n & 0xff])
        n >>= 8
    if out and out[-1] & 0x80:
        out += b"\x00"
    return bytes([len(out)]) + out


class Lab:
    def __init__(self, node):
        self.node = node
        for w in ("gz", "host", "attacker"):
            node.rpc("createwallet", w)
        self.addr = node.rpc("getnewaddress", "", "bech32m", wallet="gz")
        mine_blocks(node.rpc, 150, self.addr)
        self.incr = sats(node.rpc("getnetworkinfo")["incrementalfee"])   # sat/kvB
        outs = {node.rpc("getnewaddress", "", "bech32m", wallet="attacker"): 0.002 for _ in range(120)}
        node.rpc("sendmany", "", outs, 0, "", [], True, None, "unset", 2, wallet="gz")
        outs = {node.rpc("getnewaddress", "", "bech32m", wallet="host"): HOST_COIN / 1e8 for _ in range(200)}
        node.rpc("sendmany", "", outs, 0, "", [], True, None, "unset", 2, wallet="gz")
        node.rpc("generatetoaddress", 1, self.addr)
        self.used = set()

    def spk(self, wallet, kind="bech32m"):
        a = self.node.rpc("getnewaddress", "", kind, wallet=wallet)
        return self.node.rpc("getaddressinfo", a, wallet=wallet)["scriptPubKey"]

    def mine(self, n=1):
        mine_blocks(self.node.rpc, n, self.addr)

    def coin(self, wallet, amount):
        for u in self.node.rpc("listunspent", 1, 9999999, [], True, wallet=wallet):
            k = (u["txid"], u["vout"])
            if k not in self.used and abs(u["amount"] - amount / 1e8) < 1e-9:
                self.used.add(k)
                return u
        raise RuntimeError(wallet + " has no coin left")

    def confs(self, txid):
        try:
            return self.node.rpc("getrawtransaction", txid, True).get("confirmations", 0)
        except RuntimeError:
            return -1


class Core:
    """hostpath_regtest: one command a line, the answer lines, then "end"."""

    def __init__(self, tool):
        self.p = subprocess.Popen([tool], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)

    def cmd(self, line):
        self.p.stdin.write(line + "\n")
        self.p.stdin.flush()
        out = []
        while True:
            r = self.p.stdout.readline()
            if not r:
                sys.exit("the driver stopped")
            w = r.split()
            if w == ["end"]:
                return out
            out.append(w)

    def quit(self):
        self.p.stdin.write("quit\n")
        self.p.stdin.flush()
        self.p.wait(timeout=30)


class Run:
    def __init__(self, lab, tool, label, budget):
        self.lab, self.node, self.label = lab, lab.node, label
        node = self.node
        self.secret = os.urandom(32)
        self.hash = hashlib.sha256(self.secret).digest()
        self.h = node.rpc("getblockcount") + 3
        self.ws = (b"\x63\xa8\x20" + self.hash + b"\x87\x67" + scriptnum(self.h) + b"\xb1\x75\x51\x68")
        pay_spk = "0020" + hashlib.sha256(self.ws).hexdigest()
        # the host's commitment, confirmed: the payment output (STAKE)
        raw = node.rpc("createrawtransaction", [], [{node.rpc("decodescript", pay_spk)["address"]: btc(STAKE)}])
        fund = node.rpc("fundrawtransaction", raw, {"fee_rate": 2}, wallet="gz")["hex"]
        self.pay_txid = node.rpc("sendrawtransaction", node.rpc("signrawtransactionwithwallet", fund, wallet="gz")["hex"])
        lab.mine()
        dec = node.rpc("getrawtransaction", self.pay_txid, True)
        self.pay_vout = next(o["n"] for o in dec["vout"] if o["scriptPubKey"]["hex"] == pay_spk)
        self.pay_spk = pay_spk
        # the HTLC-timeout: v3, lock time h, no fee, a keyed anchor (330) to the host
        self.anchor_spk = lab.spk("host")          # P2TR, keyed to the host (A_h): 330 is its dust floor
        self.host_spk = lab.spk("host")
        self.timeout = ser_wtx(3, [(self.pay_txid, self.pay_vout, 0xfffffffd)],
                               [(STAKE - 330, self.host_spk), (330, self.anchor_spk)], self.h, [[b"", self.ws]])
        td = node.rpc("decoderawtransaction", self.timeout)
        self.timeout_txid, tvs = td["txid"], td["vsize"]
        self.deadline = self.h + WINDOW
        self.core = Core(tool)
        e, l, m = budget
        self.core.cmd(f"begin {STAKE} {self.deadline} 6 {e} {l} {m} {lab.incr} {self.hash.hex()} {self.timeout_txid} "
                      f"{tvs} 0 1 330 {self.pay_txid} {self.pay_vout} {self.h} {self.h} {EST} {STAKE}")
        self.children = {}                # txid -> fee
        self.kinds = {}                   # txid -> the core's push kind
        self.sent = set()
        self.repeats = 0
        self.att_mined = []               # (txid, fee)
        self.settled = []
        self.alerts = []
        self.cycles = 0
        self.tip = node.rpc("getblockcount")

    # ---- the host ----
    def child(self, fee, lock):
        c = self.lab.coin("host", HOST_COIN)
        total = 330 + HOST_COIN
        raw = ser_tx(3, [(self.timeout_txid, 1, 0xfffffffd), (c["txid"], c["vout"], 0xfffffffd)],
                     [(total - fee, self.host_spk)], lock)
        prev = [{"txid": self.timeout_txid, "vout": 1, "scriptPubKey": self.anchor_spk, "amount": btc(330)},
                {"txid": c["txid"], "vout": c["vout"], "scriptPubKey": c["scriptPubKey"], "amount": c["amount"]}]
        tx = self.node.rpc("signrawtransactionwithwallet", raw, prev, wallet="host")["hex"]
        return tx, self.node.rpc("decoderawtransaction", tx)["txid"]

    def act(self, lines):
        for w in lines:
            if w[0] == "push":
                level, kind, fee, lock = int(w[1]), int(w[2]), int(w[3]), int(w[4])
                for _ in range(3):
                    tx, txid = self.child(fee, lock)
                    r = self.core.cmd(f"pushed {level} {txid} {fee}")
                    if r and r[0] == ["fresh", "1"]:
                        break
                    fee += 1                  # not fresh: one sat dearer
                if tx in self.sent:
                    self.repeats += 1
                self.sent.add(tx)
                self.children[txid] = fee
                self.kinds[txid] = kind
                try:
                    self.node.rpc("submitpackage", [self.timeout, tx])
                except RuntimeError:
                    pass                      # a claim in the mempool outbids it: the next tip
            elif w[0] == "settle":
                self.settled.append(w[1])
            elif w[0] == "alert":
                self.alerts.append(int(w[1]))

    def at_tip(self):
        self.tip = self.node.rpc("getblockcount")
        if self.lab.confs(self.timeout_txid) >= 1:
            sp = None
            for c in self.children:
                if self.lab.confs(c) >= 1:
                    sp = c
            h = self.tip - self.lab.confs(self.timeout_txid) + 1
            self.core.cmd(f"confirmed 0 {h} {sp or '-'}")
        self.act(self.core.cmd(f"tip {self.tip} {EST}"))

    # ---- the attacker ----
    def cycle(self):
        node, lab = self.node, self.lab
        r = node.rpc("gettxspendingprevout", [{"txid": self.timeout_txid, "vout": 1}])
        hsp = r[0].get("spendingtxid") if r else None
        if hsp is None or self.lab.confs(self.timeout_txid) != 0:
            return 0
        hent = node.rpc("getmempoolentry", hsp)
        hfee = sats(hent["fees"]["base"])
        a = lab.coin("attacker", 200000)
        att_spk = lab.spk("attacker")
        ins = [(self.pay_txid, self.pay_vout, 0xfffffffd), (a["txid"], a["vout"], 0xfffffffd)]
        total = STAKE + 200000

        def claim(fe):
            raw = ser_tx(3, ins, [(total - fe, att_spk)])
            prev = [{"txid": self.pay_txid, "vout": self.pay_vout, "scriptPubKey": self.pay_spk, "amount": btc(STAKE),
                     "witnessScript": self.ws.hex()},
                    {"txid": a["txid"], "vout": a["vout"], "scriptPubKey": a["scriptPubKey"], "amount": a["amount"]}]
            part = node.rpc("signrawtransactionwithwallet", raw, prev, wallet="attacker")["hex"]
            wit = [bytes.fromhex(x) for x in node.rpc("decoderawtransaction", part)["vin"][1]["txinwitness"]]
            return ser_wtx(3, ins, [(total - fe, att_spk)], 0, [[self.secret, b"\x01", self.ws], wit])

        vc = node.rpc("decoderawtransaction", claim(1000))["vsize"]
        fe = hfee + math.ceil(lab.incr * vc / 1000) + 1
        c = claim(fe)
        ctxid = node.rpc("sendrawtransaction", c)
        self.act(self.core.cmd(f"spent {self.pay_txid} {self.pay_vout} {ctxid} 0 2 {c}"))
        dins = [(a["txid"], a["vout"], 0xfffffffd)]
        cprev = [{"txid": a["txid"], "vout": a["vout"], "scriptPubKey": a["scriptPubKey"], "amount": a["amount"]}]
        probe = node.rpc("signrawtransactionwithwallet", ser_tx(2, dins, [(199000, att_spk)]), cprev, wallet="attacker")["hex"]
        vd = node.rpc("decoderawtransaction", probe)["vsize"]
        fd = max(fe + math.ceil(lab.incr * vd / 1000) + 1, math.ceil(MARKET * vd / 1000) + 1)
        d = node.rpc("signrawtransactionwithwallet", ser_tx(2, dins, [(200000 - fd, att_spk)]), cprev, wallet="attacker")["hex"]
        dtxid = node.rpc("sendrawtransaction", d)
        self.att_mined.append((dtxid, fd))
        r = node.rpc("gettxspendingprevout", [{"txid": self.pay_txid, "vout": self.pay_vout}])
        if not (r and r[0].get("spendingtxid")):
            self.act(self.core.cmd(f"gone {self.pay_txid} {self.pay_vout} {ctxid}"))   # re-pushed at once
        self.cycles += 1
        return fd

    def attacker_spent(self):
        return sum(f for t, f in self.att_mined if self.lab.confs(t) >= 1)

    def block(self, attack):
        if attack:
            for _ in range(3):            # again while the host's re-push put the HTLC-timeout back
                if not self.cycle():
                    break
        self.lab.mine()
        self.at_tip()

    def state(self):
        w = self.core.cmd("state")[0]
        return {"paid": int(w[1]), "conflicts": int(w[2]), "suspected": int(w[3]), "L": int(w[4])}


def scenario(lab, tool, label, budget):
    r = Run(lab, tool, label, budget)
    while r.tip < r.h:
        r.lab.mine()
        r.at_tip()
    r.at_tip()
    while r.tip < r.deadline and r.lab.confs(r.timeout_txid) < 1:
        r.block(r.attacker_spent() < STAKE)
    for _ in range(2):
        r.block(False)
    st = r.state()
    att = r.attacker_spent()
    conf_child = [t for t in r.children if lab.confs(t) >= 1]
    paid_chain = sum(r.children[t] for t in conf_child)
    tconf = lab.confs(r.timeout_txid)
    at = r.tip - tconf + 1 if tconf >= 1 else None
    print(f"{label}: h {r.h} deadline {r.deadline}; cycles {r.cycles}; attacker mined {att}; timeout confirmed at {at}; "
          f"host paid {paid_chain}; core {st}; pushes {len(r.children)}; alerts {r.alerts}", flush=True)
    check(r.settled and r.settled[0] == r.secret.hex() and len(r.settled) == 1,
          f"{label}: the secret from the first conflict's witness, once (settle upstream at once)")
    check(st["conflicts"] == r.cycles and st["suspected"] == r.cycles,
          f"{label}: every conflict counted ({st['conflicts']}), each that vanished suspected ({st['suspected']}); never an alert")
    check(r.repeats == 0, f"{label}: CYC-3, every push a fresh txid ({len(r.children)})")
    return r, st, att, at, paid_chain


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir:
        print("GZ_BITCOIN_BIN not set: skipped")
        return 77
    tool, work = sys.argv[1], sys.argv[2]
    shutil.rmtree(work, ignore_errors=True)
    node = Node(bindir, os.path.join(work, "node"))
    try:
        lab = Lab(node)
        print(f"incremental relay fee {lab.incr} sat/kvB, market {MARKET}", flush=True)
        r, st, att, at, paid = scenario(lab, tool, "CLIMB", (2500, 9000, 2 ** 62))
        check(att >= STAKE, f"CLIMB: the attacker spent at least the stake ({att} >= {STAKE}) before giving up")
        check(at is not None and at <= r.deadline, f"CLIMB: the HTLC-timeout confirmed by the deadline ({at} <= {r.deadline})")
        check(paid <= STAKE * 90 // 100, f"CLIMB: the host's fees ({paid}) inside the late budget")
        check(st["paid"] == paid, f"CLIMB: the core's paid is the chain's ({st['paid']} = {paid})")
        check(1 in r.alerts and 3 not in r.alerts, "CLIMB: DONE alerted, never PAST")
        r.core.quit()
        r, st, att, at, paid = scenario(lab, tool, "PLAIN", (0, 0, STAKE))
        check(att < STAKE, f"PLAIN: stalled for less than the stake ({att} < {STAKE})")
        check(at is None or at > r.deadline, "PLAIN: the HTLC-timeout not confirmed by the deadline")
        check(3 in r.alerts, "PLAIN: PAST alerted (a chain fact)")
        plain = [f for t, f in r.children.items() if r.kinds[t] == 2]
        inc = math.ceil(lab.incr * 153 / 1000)
        check(plain and max(plain) - min(plain) <= 2, "PLAIN: the tip's push at the estimate every block, never a climb")
        check(max(r.children.values()) <= min(plain) + 2 * inc + 2,
              "PLAIN: an eviction push and a re-push at most an increment each above the tip's push")
        r.core.quit()
    finally:
        node.stop()
    print("RESULT: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
