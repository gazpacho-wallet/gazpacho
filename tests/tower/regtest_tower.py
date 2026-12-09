#!/usr/bin/env python3
"""The tower on regtest: a member offline, the host publishes a revoked
state, the tower answers (docs/design-2026-12/TOWER-BUILD.md TB-T0, TB-T1;
spec/watchtower.md 4; WT-T1, T2, T3, T6, the climb under relative locks,
a restart, E5's reorg, and the network refusal).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

    regtest_tower.py TOWER_TEST_EXE CLIENT_EXE WORKDIR

Needs GZ_BITCOIN_BIN (exit 77 without it). One regtest node of its own at the
project's rate (relay floor and incremental relay fee 0.1 sat/vB).

The fixture (WTB-7) is key-less, so that no signing library is needed: each
revoked commitment T is a version-2 transaction whose outputs are P2WSH
scripts with a hash-locked penalty branch, the revocation secret R standing in
for the revocation key:

    to_local    IF SHA256 <H> EQUAL ELSE <D> CSV DROP TRUE ENDIF
    payment     IF SHA256 <H> EQUAL ELSE TRUE ENDIF       (the host's HTLC transaction at once)
    HTLC out    as to_local                               (the second stage)

Penalty rungs reveal R and pay the member's payout script; the host's paths
are the ELSE branches. Version 2 rather than channel.md's TRUC version 3, so
that several rungs can join T in the mempool (TWR-3); the tower is the same
for either. The member's wallet process never runs: the blobs are uploaded
before the breach and nothing of the member's acts after it.

Every amount is asserted to the satoshi: what the member's payout script
receives from each penalty is the swept value less that rung's fee, and the
host's path gets nothing. The first case is the control: with no tower the
host's delayed path takes to_local.
"""
import hashlib
import os
import shutil
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "program"))
from regtest_kit import Coins, Net, Node, core_bins, ser_tx  # noqa: E402

TOWER, CLIENT, WORK = sys.argv[1], sys.argv[2], sys.argv[3]
D = 20                 # the host's delay on to_local and on the HTLC output (blocks)
BURY = 3               # the tower's B in this test
FAILS = []


def check(cond, what):
    if not cond:
        FAILS.append(what)
        print("FAIL:", what, flush=True)
    else:
        print("ok:", what, flush=True)


# ------------------------------------------------------------------ scripts

def push(b):
    assert len(b) < 76
    return bytes([len(b)]) + b


def num(n):
    if n == 0:
        return b"\x00"
    if n <= 16:
        return bytes([0x50 + n])
    b = n.to_bytes((n.bit_length() + 8) // 8, "little")
    return push(b)


def s_local(h, d=D):
    return b"\x63\xa8" + push(h) + b"\x87\x67" + num(d) + b"\xb2\x75\x51\x68"


def s_pay(h):
    return b"\x63\xa8" + push(h) + b"\x87\x67\x51\x68"


def p2wsh(script):
    return "0020" + hashlib.sha256(script).hexdigest()


def varint(n):
    if n < 0xfd:
        return bytes([n])
    return b"\xfd" + n.to_bytes(2, "little")


def seg_tx(version, ins, outs, locktime=0):
    """ins: [(txid display hex, vout, sequence, [witness items])]; outs: [(sat, spk hex)]. Raw bytes."""
    b = version.to_bytes(4, "little") + b"\x00\x01" + varint(len(ins))
    for txid, vout, seq, _ in ins:
        b += bytes.fromhex(txid)[::-1] + vout.to_bytes(4, "little") + b"\x00" + seq.to_bytes(4, "little")
    b += varint(len(outs))
    for sat, spk in outs:
        s = bytes.fromhex(spk)
        b += sat.to_bytes(8, "little") + varint(len(s)) + s
    for _, _, _, wit in ins:
        b += varint(len(wit))
        for item in wit:
            b += varint(len(item)) + item
    return b + locktime.to_bytes(4, "little")


def txid_of(raw):
    """The txid (display order) without asking the node: the stripped serialization's double SHA-256."""
    v = raw[:4]
    off = 6
    n_in = raw[off]
    off += 1
    for _ in range(n_in):
        off += 36
        off += 1 + raw[off]
        off += 4
    n_out = raw[off]
    off += 1
    for _ in range(n_out):
        off += 8
        off += 1 + raw[off]
    stripped = v + raw[6:off] + raw[-4:]
    return hashlib.sha256(hashlib.sha256(stripped).digest()).digest()[::-1].hex()


# ---------------------------------------------------------------- the blob

def record(kind, body):
    return bytes([kind]) + struct.pack(">I", len(body)) + body


def plaintext(ladders, size=4096, send_by_delta=121, rush=6):
    """ladders: [(target, spent txid display hex, vout, [rung raw bytes])]."""
    b = record(1, bytes([1]) + struct.pack(">IH", send_by_delta, rush))
    for target, txid, vout, rungs in ladders:
        body = bytes([target]) + bytes.fromhex(txid)[::-1] + struct.pack(">I", vout) + bytes([len(rungs)])
        for r in rungs:
            body += struct.pack(">I", len(r)) + r
        b += record(2, body)
    assert len(b) + 5 <= size
    return b + record(0, bytes(size - len(b) - 5))


# ----------------------------------------------------------------- harness

class Tower:
    running = []

    def __init__(self, node, name, network="regtest"):
        self.dir = os.path.join(WORK, name)
        os.makedirs(self.dir, exist_ok=True)
        self.conf = os.path.join(WORK, name + ".conf")
        self.log = os.path.join(WORK, name + ".log")
        with open(self.conf, "w") as f:
            f.write("network=%s\nstate_dir=%s\nrpc_port=%d\nrpc_cookie=%s\npoll_ms=150\nbury_depth=%d\n"
                    "rescan_depth=300\n" % (network, self.dir, node.rpc_port,
                                            os.path.join(node.dir, "regtest", ".cookie"), BURY))
            if os.geteuid() == 0:
                f.write("test_allow_root=1\n")
        self.proc = None

    def start(self):
        before = self.text().count("started") if os.path.exists(self.log) else 0
        self.out = open(self.log, "a")
        self.proc = subprocess.Popen([TOWER, "--config", self.conf], stdout=self.out, stderr=subprocess.STDOUT)
        Tower.running.append(self)
        deadline = time.time() + 30
        while time.time() < deadline:
            if os.path.exists(os.path.join(self.dir, "tower.pub")) and self.text().count("started") > before:
                with open(os.path.join(self.dir, "tower.pub")) as f:
                    self.key = f.read().strip()
                return
            if self.proc.poll() is not None:
                raise SystemExit("the tower exited at start:\n" + self.text())
            time.sleep(0.1)
        raise SystemExit("the tower did not start")

    def stop(self):
        if self.proc and self.proc.poll() is None:
            self.proc.terminate()
            self.proc.wait(timeout=30)
        self.proc = None

    def text(self):
        with open(self.log) as f:
            return f.read()

    def request(self, name, args):
        inbox = os.path.join(self.dir, "inbox")
        tmp = os.path.join(WORK, name + ".req")
        subprocess.run([CLIENT] + args + [tmp], check=True)
        os.rename(tmp, os.path.join(inbox, name + ".req"))
        rep = os.path.join(inbox, name + ".rep")
        deadline = time.time() + 30
        while not os.path.exists(rep):
            if time.time() > deadline:
                raise SystemExit("no answer to " + name)
            time.sleep(0.05)
        return rep


class Member:
    """A member's session at the tower: it uploads and is then gone."""
    count = 0

    def __init__(self, tower, size=4096):
        Member.count += 1
        self.tower, self.size = tower, size
        self.key = os.path.join(WORK, "member%d.key" % Member.count)
        subprocess.run([CLIENT, "keygen", self.key], check=True)
        rep = tower.request("open%d" % Member.count, ["open", self.key, tower.key, str(size)])
        r = subprocess.run([CLIENT, "ack", self.key, tower.key, rep], capture_output=True, text=True).stdout
        check(r.startswith("reason=0"), "session opened (%s)" % r.strip())

    def store(self, trigger_txid, pt, retain):
        path = os.path.join(WORK, "pt-%s" % trigger_txid[:16])
        with open(path, "wb") as f:
            f.write(pt)
        rep = self.tower.request("store-%s" % trigger_txid[:16],
                                 ["store", self.key, trigger_txid, path, str(retain)])
        return subprocess.run([CLIENT, "ack", self.key, self.tower.key, rep], capture_output=True,
                              text=True).stdout.strip()


def wait(cond, what, timeout=60):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if cond():
            return True
        time.sleep(0.1)
    check(False, "timed out: " + what)
    return False


def spender_of(node, txid, vout, start):
    """The confirmed transaction spending txid:vout, searching blocks from start: (tx, height) or (None, None)."""
    for h in range(start, node.tip() + 1):
        blk = node.rpc("getblock", node.rpc("getblockhash", h), 2)
        for tx in blk["tx"]:
            for i in tx["vin"]:
                if i.get("txid") == txid and i.get("vout") == vout:
                    return tx, h
    return None, None


def height_of(node, txid):
    try:
        t = node.rpc("getrawtransaction", txid, True)
    except Exception:   # not known to the node (yet)
        return None
    if "blockhash" not in t:
        return None
    return node.rpc("getblockheader", t["blockhash"])["height"]


# --------------------------------------------------------------------- run

def main():
    bins = core_bins()
    if not bins:
        print("GZ_BITCOIN_BIN not set: skipped")
        return 77
    shutil.rmtree(WORK, ignore_errors=True)
    os.makedirs(WORK)
    node = Node(list(bins.values())[0], WORK, "node", floor=0.1, incremental=0.1, listen=False)
    try:
        return run(node)
    finally:
        for t in Tower.running:
            t.stop()
        node.stop()


def run(node):
    net = Net([node])
    net.mine(101)
    coins = Coins(net)
    coins.split(12, 200000)
    payout = node.script_of(node.address("member"))
    host_spk = node.script_of(node.address("host"))

    def revoked_state(values, payments=()):
        """T: to_local and payment outputs, hash-locked with a fresh R. Returns (raw, txid, R, H)."""
        R = os.urandom(32)
        H = hashlib.sha256(R).digest()
        txid, vout, value, spk = coins.take()
        outs = [(values[0], p2wsh(s_local(H)))] + [(v, p2wsh(s_pay(H))) for v in values[1:]]
        unsigned = ser_tx(2, [(txid, vout, 0xFFFFFFFD)], outs + [(value - sum(values) - 1000, spk)])
        raw = bytes.fromhex(coins.sign(unsigned))
        return raw, txid_of(raw), R, H

    def rung(txid, vout, script, R, value, fee, seq=0xFFFFFFFD, to=None):
        return seg_tx(2, [(txid, vout, seq, [R, b"\x01", script])], [(value - fee, to or payout)])

    def htlc_tx(T_txid, vout, H, value, fee=500):
        """The host's HTLC transaction on a payment output (ELSE branch), its output delayed by D."""
        return seg_tx(2, [(T_txid, vout, 0xFFFFFFFD, [b"", s_pay(H)])], [(value - fee, p2wsh(s_local(H)))])

    tip = node.tip
    # ---- the control: no tower, the host's delayed path takes to_local after D
    raw, T, R, H = revoked_state([100000])
    node.rpc("sendrawtransaction", raw.hex())
    net.mine(1)
    host_take = seg_tx(2, [(T, 0, D, [b"", s_local(H)])], [(99000, host_spk)])
    ok, why = node.accept(host_take.hex())
    check(not ok and "non-BIP68-final" in why, "control: the host's path waits D blocks (%s)" % why)
    net.mine(D - 1)
    ok, why = node.accept(host_take.hex())
    check(ok, "control: with no tower, the host's delayed path takes to_local after D (%s)" % why)

    # ---- the tower, a restart, and the network refusal
    tower = Tower(node, "tower")
    wrong = Tower(node, "wrong", network="signet")
    r = subprocess.run([TOWER, "--config", wrong.conf], capture_output=True, text=True, timeout=60)
    check(r.returncode == 2 and "the node is on regtest" in r.stderr, "a tower configured for signet refuses a regtest node")
    with open(wrong.conf) as f:
        main_conf = f.read().replace("network=signet", "network=main")
    with open(wrong.conf, "w") as f:
        f.write(main_conf)
    r = subprocess.run([TOWER, "--config", wrong.conf, "--check"], capture_output=True, text=True, timeout=60)
    check(r.returncode == 2 and "mainnet is refused" in r.stderr, "a configuration naming mainnet is refused")
    tower.start()

    # ---- TWR-1 and TWR-3: two payment outputs, the trigger seen first in the mempool
    raw, T, R, H = revoked_state([100000, 20000, 15000])
    fees = [300, 250, 260]
    p_local = rung(T, 0, s_local(H), R, 100000, fees[0])
    p_pay1 = rung(T, 1, s_pay(H), R, 20000, fees[1])
    p_pay2 = rung(T, 2, s_pay(H), R, 15000, fees[2])
    h1, h2 = htlc_tx(T, 1, H, 20000), htlc_tx(T, 2, H, 15000)
    s1 = rung(txid_of(h1), 0, s_local(H), R, 19500, 200)
    s2 = rung(txid_of(h2), 0, s_local(H), R, 14500, 200)
    member = Member(tower)
    pt = plaintext([(0, T, 0, [p_local]), (1, T, 1, [p_pay1]), (2, txid_of(h1), 0, [s1]),
                    (1, T, 2, [p_pay2]), (2, txid_of(h2), 0, [s2])])
    ack = member.store(T, pt, tip() + 5000)
    check(ack.startswith("reason=0") and "signature=ok" in ack, "TWR-1: the state blob is acknowledged (%s)" % ack)
    # a restart between the acknowledgement and the breach: the blob survives
    tower.stop()
    tower.start()
    check("entries=2" in tower.text().split("started")[-1], "the store is read back after a restart")

    # ---- review rev2nd184 H1: blocks the tower's rung limits would refuse, just before the breach.
    # A standard transaction over 100,000 bytes (13 P2WSH inputs, each with 99 witness items of 80
    # bytes, the most policy relays), sent through the mempool; and a consensus-valid transaction
    # with 5,000 outputs, mined directly. The tower must read both blocks and answer the breach.
    drop99 = b"\x6d" * 49 + b"\x75\x51"            # 2DROP x49, DROP, TRUE: leaves one true item
    true_s = b"\x51"
    ftxid, fvout, fvalue, fspk = coins.take()
    fouts = [(10000, p2wsh(drop99))] * 13 + [(10000, p2wsh(true_s))]
    fund = coins.sign(ser_tx(2, [(ftxid, fvout, 0xFFFFFFFD)], fouts + [(fvalue - 14 * 10000 - 1000, fspk)]))
    fund_id = node.rpc("sendrawtransaction", fund)
    net.mine(1)
    big = seg_tx(2, [(fund_id, i, 0xFFFFFFFD, [b"\x5a" * 80] * 99 + [drop99]) for i in range(13)],
                 [(13 * 10000 - 3000, host_spk)])
    check(len(big) > 100000, "H1: the standard transaction is %d bytes, over the rung limit of 100,000" % len(big))
    ok, why = node.accept(big.hex())
    check(ok, "H1: it is standard: the node relays it (%s)" % why)
    node.rpc("sendrawtransaction", big.hex())
    net.mine(1)
    check(height_of(node, txid_of(big)) == tip(), "H1: the over-100,000-byte transaction is in block %d" % tip())
    wide = seg_tx(2, [(fund_id, 13, 0xFFFFFFFD, [true_s])], [(1, "51")] * 5000)
    wide_block = net.mine_only([wide.hex()])
    check(len(node.rpc("getblock", wide_block, 1)["tx"]) == 2,
          "H1: a 5,000-output transaction is in block %d" % tip())
    net.mine(1)
    # the member is gone; the host publishes T
    node.rpc("sendrawtransaction", raw.hex())
    ids = [txid_of(p_local), txid_of(p_pay1), txid_of(p_pay2)]
    wait(lambda: all(node.in_mempool(i) for i in ids), "TWR-3: every rung 0 in the mempool beside T")
    net.mine(1)
    c = tip()
    check(all(height_of(node, i) == c for i in ids) and height_of(node, T) == c,
          "TWR-3: rung 0 of every target-0 and target-1 ladder is in the block that confirms T")
    check("does not parse" not in tower.text() and "reading again" not in tower.text(),
          "H1: the tower read the blocks with the large transactions whole, block by block")
    net.mine(BURY + 1)
    for i, (vout, value, fee) in enumerate([(0, 100000, fees[0]), (1, 20000, fees[1]), (2, 15000, fees[2])]):
        tx, h = spender_of(node, T, vout, c)
        got = tx and [(round(o["value"] * 1e8), o["scriptPubKey"]["hex"]) for o in tx["vout"]]
        check(tx is not None and tx["txid"] == ids[i] and got == [(value - fee, payout)],
              "TWR-1: output %d's penalty pays the member's payout script exactly %d sat" % (vout, value - fee))
    host_late = seg_tx(2, [(T, 0, D, [b"", s_local(H)])], [(99000, host_spk)])
    net.mine(D)
    ok, why = node.accept(host_late.hex())
    check(not ok and ("missingorspent" in why or "missing-inputs" in why),
          "TWR-1: the host's to_local gets nothing, even after D (%s)" % why)
    check(spender_of(node, txid_of(h1), 0, c)[0] is None, "no second-stage rung without its HTLC transaction")
    wait(lambda: tower.text().count("state=done") >= 3, "the tower logs its three ladders done")

    # ---- TWR-2: the host's HTLC transaction wins a payment output
    raw, T, R, H = revoked_state([100000, 30000])
    p_local = rung(T, 0, s_local(H), R, 100000, 300)
    p_pay = rung(T, 1, s_pay(H), R, 30000, 250)
    hx = htlc_tx(T, 1, H, 30000)
    second = rung(txid_of(hx), 0, s_local(H), R, 29500, 220)
    m2 = Member(tower)
    ack = m2.store(T, plaintext([(0, T, 0, [p_local]), (1, T, 1, [p_pay]), (2, txid_of(hx), 0, [second])]),
                   tip() + 5000)
    check(ack.startswith("reason=0"), "TWR-2: blob acknowledged")
    net.mine_only([raw.hex(), hx.hex()])   # T and the HTLC transaction in one block: the tower never saw a mempool
    c = tip()
    wait(lambda: node.in_mempool(txid_of(second)) or height_of(node, txid_of(second)), "TWR-2: the second stage sent")
    net.mine(BURY + 1)
    tx, h = spender_of(node, txid_of(hx), 0, c)
    check(tx is not None and tx["txid"] == txid_of(second) and
          [(round(o["value"] * 1e8), o["scriptPubKey"]["hex"]) for o in tx["vout"]] == [(29500 - 220, payout)],
          "TWR-2: the second-stage penalty pays the member exactly %d sat" % (29500 - 220))
    tx, h = spender_of(node, T, 0, c)
    check(tx is not None and tx["txid"] == txid_of(p_local), "TWR-2: to_local's penalty confirms")
    wait(lambda: "state=second_stage" in tower.text(), "TWR-2: the payment ladder stops as second_stage")

    # ---- TWR-6: a blob with bad records; the good one still answers
    raw, T, R, H = revoked_state([100000, 20000, 15000])
    good = rung(T, 0, s_local(H), R, 100000, 300)
    wrong_outpoint = rung(T, 2, s_pay(H), R, 15000, 250)                     # names T:1, spends T:2
    dec0 = rung(T, 2, s_pay(H), R, 15000, 250, seq=10)
    dec1 = rung(T, 2, s_pay(H), R, 15000, 400, seq=5)                        # locks decreasing
    m3 = Member(tower)
    ack = m3.store(T, plaintext([(0, T, 0, [good]), (1, T, 1, [wrong_outpoint]), (1, T, 2, [dec0, dec1])]),
                   tip() + 5000)
    check(ack.startswith("reason=0"), "TWR-6: blob acknowledged")
    node.rpc("sendrawtransaction", raw.hex())
    net.mine(1)
    c = tip()
    wait(lambda: height_of(node, txid_of(good)) or node.in_mempool(txid_of(good)), "TWR-6: the good record sent")
    net.mine(BURY + 1)
    tx, _ = spender_of(node, T, 0, c)
    check(tx is not None and round(tx["vout"][0]["value"] * 1e8) == 100000 - 300,
          "TWR-6: the good record's penalty pays exactly %d sat" % (100000 - 300))
    check(spender_of(node, T, 1, c)[0] is None and spender_of(node, T, 2, c)[0] is None,
          "TWR-6: nothing is sent from the bad records")
    # the stop lines are written by the tower's loop, not before the penalty reaches the node
    wait(lambda: tower.text().count("state=bad_record") >= 2, "TWR-6: both bad records logged")
    check(tower.text().count("state=bad_record") >= 2, "TWR-6: both bad records logged")

    # ---- the climb under relative locks: rung 0 below the relay floor, rung 1 at lock_1
    raw, T, R, H = revoked_state([100000])
    sbd, rush = 21, 1                                  # L = 20: locks 0, 10, 20
    r0 = rung(T, 0, s_local(H), R, 100000, 1)          # 1 sat: refused by the relay floor
    r1 = rung(T, 0, s_local(H), R, 100000, 400, seq=10)
    r2 = rung(T, 0, s_local(H), R, 100000, 800, seq=20)
    m4 = Member(tower)
    ack = m4.store(T, plaintext([(0, T, 0, [r0, r1, r2])], send_by_delta=sbd, rush=rush), tip() + 5000)
    check(ack.startswith("reason=0"), "climb: blob acknowledged")
    node.rpc("sendrawtransaction", raw.hex())
    net.mine(1)
    c = tip()
    for _ in range(8):
        net.mine(1)
        time.sleep(0.4)
    check(spender_of(node, T, 0, c)[0] is None, "climb: rung 0 below the floor never confirms; rung 1 not yet due")
    net.mine(1)                                        # tip = c + 9: rung 1 enters the next block, c + 10
    wait(lambda: node.in_mempool(txid_of(r1)), "climb: rung 1 sent once its lock allows the next block")
    net.mine(1)
    check(height_of(node, txid_of(r1)) == c + 10, "climb: rung 1 confirms at c + lock_1 exactly")
    tx, _ = spender_of(node, T, 0, c)
    check(tx is not None and round(tx["vout"][0]["value"] * 1e8) == 100000 - 400,
          "climb: the member receives the swept value less rung 1's fee, %d sat" % (100000 - 400))
    sent = [ln for ln in tower.text().splitlines() if "rung=1" in ln and txid_of(r1) in ln]
    check(sent and all(int(ln.split("tip=")[1].split()[0]) + 1 >= c + 10 for ln in sent),
          "climb: the tower never sent rung 1 before its lock (%d sends)" % len(sent))

    # ---- review rev2nd184 M1 (E5, TWR-8): a restart mid-ladder after the blob's retain_until.
    # The blob is held until T + 2; T confirms at c; the tower restarts at c + 5, past it; rung 1
    # (lock 10) must still go out at c + 9 and confirm at c + 10.
    raw, T, R, H = revoked_state([100000])
    r0 = rung(T, 0, s_local(H), R, 100000, 1)          # below the relay floor: never confirms
    r1 = rung(T, 0, s_local(H), R, 100000, 450, seq=10)
    r2 = rung(T, 0, s_local(H), R, 100000, 800, seq=20)
    m6 = Member(tower)
    retain = tip() + 3
    ack = m6.store(T, plaintext([(0, T, 0, [r0, r1, r2])], send_by_delta=21, rush=1), retain)
    check(ack.startswith("reason=0") and "retain_until=%d" % retain in ack, "restart: blob acknowledged (%s)" % ack)
    node.rpc("sendrawtransaction", raw.hex())
    net.mine(1)
    c = tip()
    check(c < retain, "restart: T confirms at %d, inside the retention (until %d)" % (c, retain))
    for _ in range(5):
        net.mine(1)
    check(tip() > retain, "restart: the tip %d is past retain_until %d" % (tip(), retain))
    tower.stop()
    tower.start()
    wait(lambda: "armed trigger=%s" % T in tower.text().split("started")[-1],
         "restart: the rescan arms T again")
    check("armed trigger=%s" % T in tower.text().split("started")[-1],
          "restart: the blob, past its retain_until, is armed again by the rescan")
    for _ in range(3):
        net.mine(1)
        time.sleep(0.4)
    check(height_of(node, txid_of(r1)) is None, "restart: rung 1 not before its lock")
    net.mine(1)                                        # tip = c + 9
    wait(lambda: node.in_mempool(txid_of(r1)), "restart: rung 1 sent after the restart, past retain_until")
    net.mine(1)
    check(height_of(node, txid_of(r1)) == c + 10, "restart: rung 1 confirms at c + lock_1 exactly")
    tx, _ = spender_of(node, T, 0, c)
    check(tx is not None and round(tx["vout"][0]["value"] * 1e8) == 100000 - 450,
          "restart: the member receives the swept value less rung 1's fee, %d sat" % (100000 - 450))
    net.mine(BURY)

    def released_after_done():
        t = tower.text().split("started")[-1]
        return "state=done" in t and t.rfind("released ") > t.rfind("state=done")
    wait(released_after_done, "restart: once its ladder stops, the blob is released")
    check(released_after_done(), "restart: once its ladder stops, the blob is released to expire")

    # ---- E5: a reorg moves c by one block, and the climb with it
    raw, T, R, H = revoked_state([100000])
    r0 = rung(T, 0, s_local(H), R, 100000, 1)
    r1 = rung(T, 0, s_local(H), R, 100000, 400, seq=10)
    m5 = Member(tower)
    ack = m5.store(T, plaintext([(0, T, 0, [r0, r1])], send_by_delta=11, rush=1), tip() + 5000)
    check(ack.startswith("reason=0"), "reorg: blob acknowledged")
    node.rpc("sendrawtransaction", raw.hex())
    net.mine(1)
    c = tip()
    time.sleep(1)
    node.rpc("invalidateblock", node.rpc("getblockhash", c))      # T back to the mempool
    net.mine_only([])                                              # height c, without T
    net.mine(1)                                                    # T at c + 1
    c2 = height_of(node, T)
    check(c2 == c + 1, "reorg: T moved from %d to %d" % (c, c2))
    for _ in range(8):
        net.mine(1)
        time.sleep(0.4)
    check(not node.in_mempool(txid_of(r1)) and height_of(node, txid_of(r1)) is None,
          "reorg: rung 1 not sent at the old schedule (tip %d, old due %d)" % (tip(), c + 10 - 1))
    net.mine(1)
    wait(lambda: node.in_mempool(txid_of(r1)), "reorg: rung 1 sent at the new schedule")
    net.mine(1)
    check(height_of(node, txid_of(r1)) == c2 + 10, "reorg: rung 1 confirms at the new c + lock_1")

    tower.stop()
    if os.geteuid() == 0:
        rel = TOWER.replace("gazpacho-tower-test", "gazpacho-tower")
        conf = tower.conf + ".release"
        with open(tower.conf) as f:
            text = f.read().replace("test_allow_root=1\n", "")
        with open(conf, "w") as f:
            f.write(text)
        r = subprocess.run([rel, "--config", conf, "--check"], capture_output=True, text=True, timeout=60)
        check(r.returncode == 2 and "root" in r.stderr, "the release build refuses to run as root")
    print("tower log:", tower.log)
    if FAILS:
        print("%d failure(s)" % len(FAILS))
        return 1
    print("regtest_tower: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
