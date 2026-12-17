#!/usr/bin/env python3
"""program_locked_regtest: the member's locked watcher against a real chain
(rev2nd203 M-1, M-2, M-6; docs/SLICE-2-PLAN.md SL2-D1's regtest R2-9 and
R2-16, in the form the program can run today: a channel with no payment).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

    python3 -I locked_regtest.py PATH_TO_GAZPACHO_TEST WORK_DIR [MARKET]

A Bitcoin Core regtest node at a 0.1 sat/vB relay floor, read by the
program through tools/esplora-regtest.py. A host and a member program, made
from the test words "abandon ... art" (host) and "zoo ... vote" (member)
(--test-entropy-hex), open a channel over the stand-in leaf. To put that
leaf on the chain, the kickoff spends a keyless P2A output this test made
(CH_OPEN's record 30, test builds only), and this test signs the leaf with
the two factory keys it derives itself from the test words (tools/keys_ref.py
and tools/channel_ref.py, which share no code with the program). Until
design 2's tree (SL2-B9) a channel has no other path onto a chain.

  1. The host's commitment 0 is completed and logged signed (test builds),
     then revoked by an update_fee; the member holds its penalty.
  2. The member restarts LOCKED, with the key store: the watcher runs from
     the penalty file alone and watches the channel output on the chain.
  3. The chain server refuses every broadcast (a server down at the breach).
     The host's revoked commitment 0 is mined. The watcher answers with the
     penalty; nothing reaches the node.
  4. The server is back; one more block: the watcher sends the penalty
     again (exit.md 5.4, M-2) and the node takes it. The watcher sees it in
     the mempool and does not take that as confirmed.
  5. The node restarts without its saved mempool, so the penalty is gone;
     the next block, the watcher sends it again and the node takes it
     (rev2nd203 M-R2-1).
  6. Mined: the penalty spends the revoked commitment's to_local; the
     member's payout script is credited in - fee, to the sat. One block deep
     it is still sent; buried (3 blocks, B's default) the watcher takes it
     as confirmed and stops sending.
  7. The member unlocks: its node records the watcher's claim in the
     journal, written_while_locked, not checked (M-6), watches the
     outpoint, and shows the claim as fact once the chain's report says the
     penalty spent it.

Under the ladder profile (spec/channel.md 10.3a, SL2-B6c) the revoked
to_local has four rungs, at 10, 20, 50 and 200 sat/vB, locked 0, 39, 78
and 118 blocks: the watcher sends every rung, and the node refuses each
until its lock. A third argument runs instead a MARKET (5, 15, 40 or 150
sat/vB; "40late" for a watcher started 100 blocks after the breach): the
node mines nothing below the market from the breach on (-blockmintxfee),
and the rung the market lets through is mined exactly at its lock, never
before, the member's payout script credited in - that rung's fee; at
unlock the watcher's claim (rung 0's) is a fact by that rung's spend.

What R2-9 and R2-16 also ask and this cannot do yet: payments on the
revoked commitment (the program has no payment command) and the factory's
end E (no factory under the stand-in leaf).

Exits 77 (skipped) without bitcoind (GZ_BITCOIN_BIN). Standard library
only."""
import os
import re
import shutil
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import channel_ref as CR  # noqa: E402
import keys_ref as KR  # noqa: E402
import regtest_kit as K  # noqa: E402
from gzp_harness import Checks, Proc, cmd, peer_id  # noqa: E402

check = Checks()
CH_KEYS, CH_OPEN, CH_FEE = 0x7e90, 0x7e91, 0x7e92
SET_CONDITIONS = 0x0d03
FEE_CAP = 1000  # sat/kvB: the member's max_tree_feerate, its update_fee ceiling (C463)
CHP_FUNDING = 1000500
CHP_KICK = CHP_FUNDING + 240
PARENT_FEE = 2000
BURIAL = 3   # the locked watcher's burial depth (program/lwatch.c LW_BURIAL, B's default)
RATES = [10, 20, 50, 200]   # sat/vB, the ladder profile's rungs (spec/channel.md 10.3a)
LOCKS = [0, 39, 78, 118]    # floor(k L / 3), L = W - 26 = 118 at W = 144
P2A = bytes.fromhex(K.P2A)
OP_RETURN = "6a04677a7037"


def fields(line):
    return dict(w.split("=", 1) for w in line.split() if "=" in w)


def internal(display):
    return bytes.fromhex(display)[::-1].hex()


def read_tx(raw):
    """channel_ref's transaction dict from bytes (witnesses kept)."""
    i = 4
    version = int.from_bytes(raw[:4], "little")
    seg = raw[4] == 0 and raw[5] == 1
    if seg:
        i = 6

    def vi(i):
        v = raw[i]
        if v < 0xfd:
            return v, i + 1
        n = {0xfd: 2, 0xfe: 4, 0xff: 8}[v]
        return int.from_bytes(raw[i + 1:i + 1 + n], "little"), i + 1 + n
    n, i = vi(i)
    ins = []
    for _ in range(n):
        t, v = raw[i:i + 32], int.from_bytes(raw[i + 32:i + 36], "little")
        i += 36
        sl, i = vi(i)
        i += sl
        s = int.from_bytes(raw[i:i + 4], "little")
        i += 4
        ins.append([t, v, s, []])
    n, i = vi(i)
    outs = []
    for _ in range(n):
        v = int.from_bytes(raw[i:i + 8], "little")
        sl, i = vi(i + 8)
        outs.append((v, raw[i:i + sl]))
        i += sl
    if seg:
        for k in range(len(ins)):
            m, i = vi(i)
            for _ in range(m):
                sl, i = vi(i)
                ins[k][3].append(raw[i:i + sl])
                i += sl
    return {"version": version, "ins": [tuple(x) for x in ins], "outs": outs,
            "locktime": int.from_bytes(raw[i:i + 4], "little")}


def display(txid_internal):
    return txid_internal[::-1].hex()


def tweaked_secret(xh, xm, hf, mf):
    """The secret of BIP 86(KeyAgg(hf, mf)) (channel.md CN-3a), from both factory secrets."""
    L = CR.tagged("KeyAgg list", hf + mf)
    a_h = 1 if hf == mf else int.from_bytes(CR.tagged("KeyAgg coefficient", L + hf), "big") % CR.N
    a_m = 1
    x = (a_h * xh + a_m * xm) % CR.N
    Q = CR.pmul(CR.G, x)
    assert Q == CR.keyagg([hf, mf])
    if Q[1] % 2:
        x = CR.N - x
    t = int.from_bytes(CR.tagged("TapTweak", CR.xonly(Q)), "big") % CR.N
    return (x + t) % CR.N


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    market = sys.argv[3] if len(sys.argv) > 3 else None
    bins = K.core_bins()
    if not bins:
        print("skipped: no bitcoind (GZ_BITCOIN_BIN)")
        return 77
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    procs, node, shim = [], None, None
    try:
        node = K.Node(sorted(bins.items())[-1][1], work, "n0", floor=0.1)
        net = K.Net([node])
        net.mine(101)
        shim = K.Shim(node)
        coins = K.Coins(net)
        coins.split(2, 2000000)
        run(exe, work, logs, procs, node, net, shim, coins, market)
    finally:
        for p in procs:
            try:
                p.stop(5)
            except Exception:
                pass
        if shim:
            shim.stop()
        if node:
            node.stop()
    if check.failures:
        print("FAIL: %d check(s); logs in %s" % (len(check.failures), logs))
        return 1
    print("all checks passed")
    return 0


def run(exe, work, logs, procs, node, net, shim, coins, market=None):
    common = ["--test-regtest"] + shim.chain_args() + ["--chain-poll-ms", "250", "--no-interface", "--test-commands"]
    hc = Proc("host", [exe, "--data-dir", os.path.join(work, "host"), "--role", "host", "--name", "hostch",
                       "--listen", "127.0.0.1:0", "--test-entropy-hex", "00" * 32] + common, logs, stdin=True)
    procs.append(hc)
    hk = hc.wait_for(r"host key=([0-9a-f]{66})", timeout=60)
    hp = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)", timeout=60)
    if not check(hk is not None and hp is not None, "the host starts on regtest"):
        return
    hkey, port = hk.group(1), hp.group(1)
    store = os.path.join(work, "member-keystore")
    os.makedirs(store)
    runs = [0]

    def member(locked=False):
        runs[0] += 1
        a = [exe, "--data-dir", os.path.join(work, "member"), "--role", "member", "--name", "memberch",
             "--reconnect-ms", "100", "--connect", "%s@127.0.0.1:%s" % (hkey, port), "--test-key-store", store,
             "--test-entropy-hex", "ff" * 32] + common
        if locked:
            a += ["--test-stay-locked"]
        p = Proc("member-%d%s" % (runs[0], "-locked" if locked else ""), a, logs, stdin=True)
        procs.append(p)
        return p

    mc = member()
    mk_ = mc.wait_for(r"member key=([0-9a-f]{66})", timeout=60)
    if not check(mk_ is not None and mc.wait_for(r"connected peer=%s" % peer_id(hkey), timeout=60) is not None,
                 "the member starts on regtest and connects"):
        return
    mkey = mk_.group(1)
    scope, index, c = bytes([0x21]) * 32, struct.pack(">I", 3), struct.pack(">I", 7)

    def keys(p, role):
        mark = p.mark()
        p.send(cmd(CH_KEYS, (12, scope), (14, index), (16, c)))
        m = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark, timeout=20)
        return fields(m.group(1)) if m else None

    hkf, mkf = keys(hc, "host"), keys(mc, "member")
    if not check(hkf is not None and mkf is not None, "both sides give their channel keys"):
        return
    # the factory keys from the test words, independently (keys_ref.py): m/../epoch 0/(index + 1)
    xh = KR.lobby(KR.bip39_seed(KR.ART), "regtest", 0, 4, host=True)
    xm = KR.lobby(KR.bip39_seed(KR.VOTE), "regtest", 0, 4, host=False)
    hf, mf = bytes.fromhex(hkf["factory"]), bytes.fromhex(mkf["factory"])
    if not check(CR.ser(CR.pub(xh)) == hf and CR.ser(CR.pub(xm)) == mf,
                 "the test derives both factory keys from the test words (keys_ref.py), as the programs did"):
        return

    # the kickoff's parent: a keyless P2A output of ours, confirmed
    txid0, vout0, value0, spk0 = coins.take()
    pv = CHP_KICK + 240 + PARENT_FEE
    parent = coins.sign(K.ser_tx(2, [(txid0, vout0, 0xFFFFFFFD)], [(pv, K.P2A), (value0 - pv - 1000, spk0)]))
    ptxid = node.rpc("sendrawtransaction", parent)
    net.mine(1)
    rec30 = bytes.fromhex(ptxid)[::-1] + struct.pack(">I", 0)

    def bp(k):
        return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

    # C463: a member opens a channel only with an update_fee ceiling in its conditions
    mmark = mc.mark()
    mc.send(cmd(SET_CONDITIONS, (12, struct.pack(">BHQIIIHBB", 0, 0, 0, FEE_CAP, 0, 0, 0, 0, 0)),
                (14, struct.pack(">I", 0))))
    if not check(mc.wait_for(r"command-result .*status=200", start=mmark, timeout=10) is not None,
                 "the member saves conditions with a fee cap of %d sat/kvB" % FEE_CAP):
        return

    mmark, hmark = mc.mark(), hc.mark()
    mc.send(cmd(CH_OPEN, (12, bytes.fromhex(hkey)), (14, scope), (16, index), (18, c), (20, hf), (22, bp(hkf)),
                (30, rec30)))
    mo = mc.wait_for(r"node-log chan-opened channel=(\w+) role=member funding=(\w+):0", start=mmark, timeout=20)
    hc.send(cmd(CH_OPEN, (12, bytes.fromhex(mkey)), (14, scope), (16, index), (18, c), (20, mf), (22, bp(mkf)),
                (24, bytes.fromhex(mkf["K"])), (26, bytes.fromhex(mkf["payout"])), (30, rec30)))
    ho = hc.wait_for(r"node-log chan-opened channel=(\w+) role=host funding=(\w+):0", start=hmark, timeout=20)
    ms = mc.wait_for(r"node-log chan-standin channel=\w+ kickoff=([0-9a-f]+) leaf=([0-9a-f]+)", start=mmark, timeout=20)
    hs = hc.wait_for(r"node-log chan-standin channel=\w+ kickoff=([0-9a-f]+) leaf=([0-9a-f]+)", start=hmark, timeout=20)
    if not check(mo is not None and ho is not None and ms is not None and hs is not None and
                 ms.groups() == hs.groups() and mo.group(2) == ho.group(2),
                 "both sides open the channel over the same stand-in path, its kickoff spending our P2A output"):
        return
    chan, funding = mo.group(1), mo.group(2)
    kick, leaf = read_tx(bytes.fromhex(ms.group(1))), read_tx(bytes.fromhex(ms.group(2)))
    check(display(kick["ins"][0][0]) == ptxid and kick["ins"][0][1] == 0 and display(CR.txid(leaf)) == funding,
          "the kickoff spends %s:0 and the leaf's txid is the funding outpoint's" % ptxid[:16])
    c0 = hc.wait_for(r"node-log chan-own-raw channel=%s n=0 hex=([0-9a-f]+)" % chan, start=hmark, timeout=30)
    s0 = mc.wait_for(r"node-log chan-signed-other channel=%s n=0 txid=(\w+)" % chan, start=mmark, timeout=30)
    if not check(c0 is not None and s0 is not None, "commitment 0 completes; the host's is logged signed"):
        return
    c0raw = bytes.fromhex(c0.group(1))
    c0tx = read_tx(c0raw)
    revoked = display(CR.txid(c0tx))
    check(revoked == s0.group(1), "the host's signed commitment 0 is the one the member signed (%s)" % revoked[:16])

    # the stand-in path on the chain: the kickoff, then the leaf signed by this test, with its anchor child
    try:
        node.rpc("sendrawtransaction", ms.group(1))
    except K.RPCError as e:
        check(False, "the node takes the kickoff (%s)" % e)
        return
    net.mine(1)
    spk = kick["outs"][0][1]
    d = tweaked_secret(xh, xm, hf, mf)
    check(spk == b"\x51\x20" + CR.xonly(CR.pub(d)), "the kickoff's output 0 is BIP 86 of KeyAgg(host, member)")
    msg = CR.sighash(leaf, [(kick["outs"][0][0], spk)], 0, 0x00)
    leaf["ins"] = [(leaf["ins"][0][0], leaf["ins"][0][1], leaf["ins"][0][2], [CR.schnorr_sign(msg, d, bytes(32))])]
    leaf_hex = CR.tx_ser(leaf).hex()
    anchor_vout = next(i for i, (_v, s) in enumerate(leaf["outs"]) if s == P2A)
    child = K.ser_tx(3, [(funding, anchor_vout, 0xFFFFFFFD)], [(0, OP_RETURN)])
    try:
        r = node.rpc("submitpackage", [leaf_hex, child])
    except K.RPCError as e:
        check(False, "the node takes the leaf and its anchor child (%s)" % e)
        return
    net.mine(1)
    if not check(node.confirmations(funding) >= 1, "the leaf is confirmed: the channel output %s:0 is on the chain "
                                                   "(%s)" % (funding[:16], r.get("package_msg"))):
        return

    # 1. update_fee: commitment 1, and the revocation of 0
    mmark, hmark = mc.mark(), hc.mark()
    hc.send(cmd(CH_FEE, (12, bytes.fromhex(chan)), (14, struct.pack(">I", 150))))
    rv = mc.wait_for(r"node-log chan-revoked channel=%s n=0 txid=(\w+) penalties=(\d+)" % chan, start=mmark, timeout=30)
    if not check(rv is not None and rv.group(1) == revoked, "the member holds the revocation of the host's commitment 0"):
        return
    check(rv.group(2) == "4", "10.3a: four rungs against the host's to_local (%s)" % rv.group(2))
    pf = mc.wait_for(r"pfile-append n=0 count=1 record_count=1", start=mmark, timeout=20)
    check(pf is not None, "its entry (four rungs) is in the member's penalty file, the store record's count raised")
    mc.stop()
    if market is not None:
        market_run(market, member, node, net, c0, c0tx, revoked, chan, mkf, hc)
        return

    # 2. locked, with the key store: the watcher on the chain
    lk = member(locked=True)
    st = lk.wait_for(r"lwatch state=(\S+) reason=(\S+) channels=(\d+) entries=(\d+)", timeout=60)
    check(st is not None and st.groups() == ("watcher_locked", "null", "1", "1"),
          "locked: the watcher runs from the penalty file with the chain port: one channel, one entry (%s)" %
          ((st.groups() if st else None),))
    check(lk.wait_for(r"lwatch-watch-outpoint txid=%s vout=0" % internal(funding), timeout=20) is not None,
          "the locked watcher watches the channel output")
    check(lk.count(r"wallet state=unlocked") == 0 and lk.count(r"chan-resumed") == 0, "the wallet stays locked")
    time.sleep(1.0)   # the first answers for its watch

    # 3. the server refuses every broadcast; the host's revoked commitment 0 is mined
    shim.refuse_posts(True)
    mark = lk.mark()
    try:
        node.rpc("sendrawtransaction", c0.group(1))
    except K.RPCError as e:
        check(False, "the node takes the host's revoked commitment 0 (%s)" % e)
        return
    net.mine(1)
    check(node.confirmations(revoked) >= 1, "the host's revoked commitment 0 is confirmed")
    pen = lk.wait_for(r"lwatch-penalty target=0 txid=(\w+) spends=(\w+):(\d+) in=(\d+) out=(\d+) fee=(\d+) sent=(\d)",
                      start=mark, timeout=60)
    if not check(pen is not None and pen.group(2) == revoked and pen.group(7) == "1",
                 "locked: the breach is seen on the chain and answered with the penalty, handed to the chain port, "
                 "whose broadcast is queued (%s)" %
                 ((pen.groups() if pen else None),)):
        return
    ptx = pen.group(1)
    rungs = rungs_of(lk, mark, revoked)
    check(rungs is not None and rungs[0]["txid"] == ptx,
          "10.3a: the watcher answers with all four rungs, lowest first, each its rate's fee (%s)" % (rungs,))
    q1 = lk.wait_for(r"broadcast-queued id=(\d+) txid=%s" % ptx, start=mark, timeout=10)
    un1 = q1 and lk.wait_for(r"chain-broadcast id=%s outcome=unreachable" % q1.group(1), start=mark, timeout=60)
    check(un1 is not None, "the server is down: the chain port's broadcast of the penalty comes back unreachable")
    check(not node.in_mempool(ptx) and node.confirmations(ptx) is None,
          "the server is down: the penalty did not reach the node")

    # 4. the server back; one block: the penalty sent again (exit.md 5.4)
    shim.refuse_posts(False)
    mark = lk.mark()
    net.mine(1)
    rb = lk.wait_for(r"lwatch-penalty-rebroadcast txid=%s tip=(\d+) sent=1" % ptx, start=mark, timeout=60)
    check(rb is not None, "M-2: the next block, the watcher sends the pending penalty again")
    q2 = lk.find(r"broadcast-queued id=(\d+) txid=%s" % ptx, start=mark)[1] if rb else None
    acc = q2 and lk.wait_for(r"chain-broadcast id=%s outcome=accepted" % q2.group(1), start=mark, timeout=60)
    check(acc is not None, "M-2: the node accepts that second broadcast, the rebroadcast's own")
    check(K.wait_for(lambda: node.in_mempool(ptx), 60), "M-2: ... and this time the node has it")
    if rungs:
        check(all(not node.in_mempool(r["txid"]) and node.confirmations(r["txid"]) is None for r in rungs[1:]),
              "10.3a: no rung before its lock: the node refuses rungs 1 to 3 (locks 39, 78, 118)")
    seen = lk.wait_for(r"lwatch-penalty-spend txid=%s spender=%s own=1 confirmations=0 buried=0" % (ptx, ptx),
                       start=mark, timeout=60)
    check(seen is not None and lk.count(r"lwatch-penalty-confirmed", start=mark) == 0,
          "M-R2-1: the watcher sees its penalty in the mempool, and does not take that as confirmed")

    # 5. the mempool drops it (the node restarted without its saved mempool): the next block sends it again
    node.restart("-persistmempool=0")
    check(not node.in_mempool(ptx) and node.confirmations(ptx) is None,
          "M-R2-1: the node restarted with -persistmempool=0: the penalty is in no mempool and no block")
    mark = lk.mark()
    net.mine(1)
    rb = lk.wait_for(r"lwatch-penalty-rebroadcast txid=%s tip=(\d+) sent=1" % ptx, start=mark, timeout=60)
    q3 = lk.find(r"broadcast-queued id=(\d+) txid=%s" % ptx, start=mark)[1] if rb else None
    acc = q3 and lk.wait_for(r"chain-broadcast id=%s outcome=accepted" % q3.group(1), start=mark, timeout=60)
    check(rb is not None and acc is not None,
          "M-R2-1: once dropped, the penalty is sent again at the next block and the node accepts it")
    check(K.wait_for(lambda: node.in_mempool(ptx), 60), "M-R2-1: ... it is back in the mempool")

    # 6. mined, then buried: confirmed, the member paid to the sat
    mark = lk.mark()
    net.mine(1)
    check(lk.wait_for(r"lwatch-penalty-spend txid=%s spender=%s own=1 confirmations=1 buried=0" % (ptx, ptx),
                      start=mark, timeout=60) is not None,
          "M-R2-1: one block deep it is still pending (a reorganisation may undo it)")
    rb1 = lk.wait_for(r"lwatch-penalty-rebroadcast txid=%s" % ptx, start=mark, timeout=30)
    check(rb1 is not None, "M-R2-1: ... and still sent at that block")
    tx = node.rpc("getrawtransaction", ptx, True)
    vin, vout_v, fee = int(pen.group(4)), int(pen.group(5)), int(pen.group(6))
    spent_v = c0tx["outs"][int(pen.group(3))][0]
    check(node.confirmations(ptx) >= 1, "the penalty %s is confirmed" % ptx[:16])
    check(len(tx["vin"]) == 1 and tx["vin"][0]["txid"] == revoked and tx["vin"][0]["vout"] == int(pen.group(3)) and
          spent_v == vin,
          "it spends the revoked commitment's output %d, %d sat" % (int(pen.group(3)), vin))
    outs = [(int(round(o["value"] * 1e8)), o["scriptPubKey"]["hex"]) for o in tx["vout"]]
    check(outs == [(vout_v, mkf["payout"])] and vout_v == vin - fee and vout_v > 0,
          "the member's payout script is credited %d sat = %d - fee %d, and nothing else is paid" % (vout_v, vin, fee))
    net.mine(BURIAL - 1)
    check(node.confirmations(ptx) == BURIAL, "the penalty is %d blocks deep" % BURIAL)
    check(lk.wait_for(r"lwatch-penalty-confirmed txid=%s spender=%s confirmations=%d" % (ptx, ptx, BURIAL),
                      start=mark, timeout=60) is not None,
          "buried %d deep: the watcher takes it as confirmed, nothing more to send" % BURIAL)
    time.sleep(1.0)
    mark = lk.mark()
    net.mine(1)
    time.sleep(2.0)
    check(lk.count(r"lwatch-penalty-rebroadcast", start=mark) == 0, "no rebroadcast once buried")
    claims = lk.count(r"lwatch-claim written=1 txid=%s" % ptx)
    check(claims == 1, "the watcher's log holds the claim once, written while locked (%d)" % claims)
    lk.stop()
    check(lk.find(r"lwatch stopped channels=1 pending=0 ")[1] is not None, "the watcher stops with nothing pending")

    # 7. unlocked: the claim in the journal, then a fact by the chain's report
    un = member()
    rec = un.wait_for(r"node-log chan-lwclaim-recorded channel=%s n=0 penalty=%s written_while_locked=1 "
                      r"chain_checked=0 shown=reported_while_locked_not_checked" % (chan, ptx), timeout=60)
    check(rec is not None, "M-6: at unlock the node records the claim in the journal, written while locked, not checked")
    fact = un.wait_for(r"node-log chan-lwclaim-checked channel=%s n=0 penalty=%s written_while_locked=1 "
                       r"chain_checked=1 shown=fact" % (chan, ptx), timeout=60)
    check(fact is not None, "M-6: the chain shows the penalty spending what the node's own penalty spends: a fact")
    check(un.count(r"node-error") == 0 and hc.count(r"node-error") == 0, "no node-error line")
    un.stop()


def rungs_of(p, start, revoked, timeout=60):
    """The four target-0 rungs the watcher logged from `start`, lowest first, each with its
    rate's fee on the swept value; None if not so."""
    rx = r"lwatch-penalty target=0 txid=(\w+) spends=(\w+):(\d+) in=(\d+) out=(\d+) fee=(\d+) sent=(\d)"
    if not K.wait_for(lambda: p.count(rx, start=start) >= 4, timeout):
        return None
    out, at = [], start
    for _ in range(4):
        i, m = p.find(rx, start=at)
        out.append({"txid": m.group(1), "spends": m.group(2), "vout": int(m.group(3)), "in": int(m.group(4)),
                    "out": int(m.group(5)), "fee": int(m.group(6))})
        at = i + 1
    if any(r["spends"] != revoked or r["in"] != out[0]["in"] or r["out"] != r["in"] - r["fee"] for r in out):
        return None
    if any(out[k]["fee"] <= out[k - 1]["fee"] for k in range(1, 4)):
        return None
    return out


def market_run(market, member, node, net, c0, c0tx, revoked, chan, mkf, hc):
    """The breach against a market: the node mines nothing below `market` sat/vB from the revoked
    commitment on; the lowest rung at or above it is mined exactly at its lock."""
    late = market.endswith("late")
    rate = int(market[:-4] if late else market)
    want = next(k for k, r in enumerate(RATES) if r >= rate)
    lk = None
    if not late:
        lk = member(locked=True)
        st = lk.wait_for(r"lwatch state=(\S+) reason=(\S+) channels=(\d+) entries=(\d+)", timeout=60)
        check(st is not None and st.groups() == ("watcher_locked", "null", "1", "1"), "locked: the watcher runs")
        time.sleep(1.0)
    # the market: blocks take nothing below `rate` (relayed still from 0.1 sat/vB)
    node.restart("-blockmintxfee=" + K.btc_kvb(rate))
    try:
        node.rpc("sendrawtransaction", c0.group(1))
    except K.RPCError as e:
        check(False, "the node takes the host's revoked commitment 0 (%s)" % e)
        return
    net.mine_only([revoked])
    c = node.tip()
    check(node.confirmations(revoked) == 1, "the host's revoked commitment 0 is confirmed at %d (market %d sat/vB)" % (c, rate))
    start = c + 100 if late else c
    if late:
        net.mine(100)
        lk = member(locked=True)
        check(lk.wait_for(r"lwatch state=watcher_locked", timeout=60) is not None,
              "late: the watcher starts locked 100 blocks after the breach")
    # a late watcher first links the breach's confirmation, 100 deep, to its checked chain
    # (ports/chain link_step: about a minute for a hundred headers at the servers' pace)
    rungs = rungs_of(lk, 0, revoked, timeout=300 if late else 60)
    if not check(rungs is not None, "the watcher sends the four rungs, lowest first (%s)" % (rungs,)):
        return
    for k, r in enumerate(rungs):
        tx = node.rpc("decoderawtransaction", node_raw(lk, r["txid"])) if node_raw(lk, r["txid"]) else None
        check(tx is not None and r["fee"] == -(-RATES[k] * tx["vsize"] // 1) and tx["vin"][0]["sequence"] ==
              (0xFFFFFFFF if k == 0 else LOCKS[k]),
              "rung %d: %d sat/vB on its %s vB (fee %d), locked %d blocks" %
              (k, RATES[k], tx and tx["vsize"], r["fee"], LOCKS[k]))
    # the rung the market lets through, at its lock; for a late watcher, at once if unlocked
    at = max(c + LOCKS[want], start + 1)
    if at - 2 > node.tip():
        net.mine(at - 2 - node.tip())
    if at - 1 > node.tip():
        # one block before the rung may enter a block: the node refuses it (non-final), nothing spends to_local
        mark = lk.mark()
        tip = node.tip()
        lk.wait_for(r"lwatch-penalty-rebroadcast txid=%s tip=%d" % (rungs[want]["txid"], tip), start=0, timeout=60)
        time.sleep(1.0)
        check(not node.in_mempool(rungs[want]["txid"]) and node.confirmations(rungs[want]["txid"]) is None,
              "no rung before its lock: at tip %d rung %d (lock %d) is refused" % (tip, want, LOCKS[want]))
        check(all(node.confirmations(r["txid"]) in (None, 0) for r in rungs),
              "below the market, nothing is mined before the rung's lock")
        net.mine(1)
    check(K.wait_for(lambda: node.in_mempool(rungs[want]["txid"]), 60),
          "rung %d (%d sat/vB) is in the mempool for the block at %d" % (want, RATES[want], at))
    net.mine(1)
    ptx = rungs[want]["txid"]
    check(node.confirmations(ptx) == 1 and node.tip() == at,
          "market %d sat/vB: rung %d (%d sat/vB) is mined at %d = breach + %d%s" %
          (rate, want, RATES[want], node.tip(), node.tip() - c, " (late watcher)" if late else ""))
    for k, r in enumerate(rungs):
        if k != want:
            check(node.confirmations(r["txid"]) in (None, 0), "rung %d is not mined" % k)
    tx = node.rpc("getrawtransaction", ptx, True)
    outs = [(int(round(o["value"] * 1e8)), o["scriptPubKey"]["hex"]) for o in tx["vout"]]
    vin = c0tx["outs"][rungs[want]["vout"]][0]
    check(tx["vin"][0]["txid"] == revoked and vin == rungs[want]["in"] and
          outs == [(vin - rungs[want]["fee"], mkf["payout"])],
          "the member's payout script is credited %d sat = %d - fee %d, nothing else paid" %
          (vin - rungs[want]["fee"], vin, rungs[want]["fee"]))
    check(rungs[want]["fee"] <= vin // 2, "the fee is at most half the output")
    net.mine(BURIAL - 1)
    check(lk.wait_for(r"lwatch-penalty-confirmed txid=%s spender=%s confirmations=%d" % (ptx, ptx, BURIAL),
                      timeout=60) is not None, "buried: the watcher takes rung %d as confirmed" % want)
    if want:
        check(lk.wait_for(r"lwatch-penalty-confirmed txid=%s spender=%s confirmations=%d" %
                          (rungs[0]["txid"], ptx, BURIAL), timeout=30) is not None,
              "rung 0's outpoint spent by rung %d: the member's own, not taken" % want)
    check(lk.count(r"lwatch-penalty-outpoint-taken") == 0, "nothing reported taken")
    claims = lk.count(r"lwatch-claim written=1 ")
    check(claims == 1 and lk.count(r"lwatch-claim written=1 txid=%s" % rungs[0]["txid"]) == 1,
          "one claim for the ladder, naming rung 0 (%d)" % claims)
    lk.stop()
    check(lk.find(r"lwatch stopped channels=1 pending=0 ")[1] is not None, "the watcher stops with nothing pending")
    un = member()
    fact = un.wait_for(r"node-log chan-lwclaim-checked channel=%s n=0 penalty=%s written_while_locked=1 "
                       r"chain_checked=1 shown=fact" % (chan, rungs[0]["txid"]), timeout=60)
    check(fact is not None, "at unlock the claim (rung 0) is a fact: rung %d of its ladder spent the output" % want)
    check(un.count(r"node-error") == 0 and hc.count(r"node-error") == 0, "no node-error line")
    un.stop()


def node_raw(p, txid):
    """The raw bytes the watcher sent for `txid` (test builds log them), as hex, or None."""
    rx = re.compile(r"test-broadcast-raw len=\d+ hex=([0-9a-f]+)")
    for line in list(p.lines):
        m = rx.search(line)
        if m and display(CR.txid(read_tx(bytes.fromhex(m.group(1))))) == txid:
            return m.group(1)
    return None


if __name__ == "__main__":
    sys.exit(main())
