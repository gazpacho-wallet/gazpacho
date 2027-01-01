#!/usr/bin/env python3
"""program_d2_open_regtest (docs/notes/d2-open.md 3.2 R5, 6 and 13, T1's opening
part; B9b): the first channels of a design-2 factory, opened inside its
creation round by separate gazpacho-test processes, each with its own real
signer, on a real Bitcoin Core regtest node.

    python3 -I d2_open_regtest.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

Exits 77 (skipped) when BITCOIN_BIN_DIR holds no bitcoind. Every fee here is
0.1 sat/vB. Test builds only: a release build refuses term 40 (switch S-A).

  1. A host with one real coin and three members form a design-2 factory. With
     every partial signature in, the host's signer holds the tree (at=r4), and
     the host opens each member's channel at its own reservation. Checked:
     commitment 0 is the same transaction on both sides, by txid, each side
     signing the other's; the host's own, parsed, spends the leaf and pays the
     host 100,000 sat of the leaf's 100,253 and the member nothing; every
     channel has its own c; K is the key of each member's payout script, record
     64's (its BIP 86 internal key by tools/keys_ref.py for the members whose
     words are known), which is the only K its signer signs for; the results
     leave the host only after the third channel is stored, and every member
     acks. No channel_ready is sent. (That no payment engine starts is checked
     inside the node: op_attempts of tests/node/chan_opening.h.)
     Meanwhile m3 is stopped (SIGSTOP) before it answers, m1 is killed once its
     channel is stored on both sides and started again: its own signer holds the round's tree
     again, its channel is back with both commitments 0 and signs nothing more,
     and after m3 goes on the same attempt ends with m1's ack.
  2. The journals' order: the member's channel_open and its reservation at
     state 2 in one batch, after its partial signatures and before commitment
     0; the host's reservation at state 1 alone, then state 2 with
     channel_open.
  3. The host does not fund: its recovery plan for a design-2 factory is not
     built (docs/MILESTONE-PLAN.md M4, "Host's design-2 recovery"), and
     spec/exit.md 6.8 lets no host sign a funding without one. The lobby ends
     Failed with no node error, nothing is broadcast, and the coin is unspent.
     [MILESTONE-ONLY] replaced by T1's funding and burial when that lands.
  4. A member started again after its lobby ended: with no lobby to take the
     terms from, its signer holds no tree and binds nothing (fail closed), and
     nothing is opened, signed or sent. Its channel was opened, so its payout
     index may still be paid: it opens its payout wallet at that start, and
     takes no index (SOLO-SWITCHES.md row 35; a member whose reservation was
     retired opens none: program_d2_ready_regtest 2).
Every process is checked for no node-error, repair or fatal line.
"""
import os
import signal
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
from gzp_harness import kill_all  # noqa: E402
import d2_ready_regtest as D  # noqa: E402
import keys_ref as KR  # noqa: E402
from lobby import conditions, started  # noqa: E402
from slice1 import FUNDED_SAT, ChainWorld, Regtest, Terms, has  # noqa: E402

check = D.check
REC_OPEN, REC_COMMIT0 = 0x00050002, 0x00050006
LEAF_SAT, HOST_SAT, ANCHOR_SAT = 100253, 100000, 240   # the other 13 sat are the commitment's fee
P2A = "51024e73"


def lines(p, pattern):
    """Every match of `pattern` in p's log so far."""
    out, at = [], 0
    while True:
        i, m = p.find(pattern, at)
        if i is None:
            return out
        out.append((i, m))
        at = i + 1


def parse_tx(raw):
    """(inputs as (txid, vout), outputs as (sat, script hex)) of a serialized transaction."""
    b = bytes.fromhex(raw)
    at = [6 if b[4:6] == b"\x00\x01" else 4]

    def take(n):
        v = b[at[0]:at[0] + n]
        at[0] += n
        return v

    def num():
        n = take(1)[0]
        return n if n < 0xfd else int.from_bytes(take(2), "little")
    ins, outs = [], []
    for _ in range(num()):
        ins.append((take(32).hex(), int.from_bytes(take(4), "little")))
        take(num())
        take(4)
    for _ in range(num()):
        v = int.from_bytes(take(8), "little")
        outs.append((v, take(num()).hex()))
    return ins, outs


def records(bs, rtype):
    return [(i, D.fields(r[1])) for i, b in enumerate(bs) for r in b if r[0] == rtype]


def openings(name, h, ms, tag):
    """The channels as the logs tell them: {member: (channel, host's own txid, member's own txid)}."""
    got = {}
    stored = h.wait_for(r"sign-outcome scope=%s" % tag, timeout=240)
    check(stored is not None, "%s: the round ends at the host" % name)
    for n, m in ms.items():
        opened = getattr(m, "first", m)   # the run that opened the channel: m1's first
        check(m.wait_for(r"sign-outcome scope=%s .*outcome=1\b" % tag, timeout=60) is not None,
              "%s: %s holds its final signatures and acks" % (name, n))
        o = lines(opened, r"chan-opening channel=(\w+) role=member")
        if not check(len(o) == 1 and opened.count(r"chan-open-stored channel=") == 1, "%s: %s opens one channel" % (name, n)):
            continue
        ch = o[0][1].group(1)
        a = {(who, w): lines(p, r"chan-%s channel=%s n=0 txid=(\w{64})" % (w, ch))
             for who, p in (("h", h), ("m", opened)) for w in ("own", "signed-other")}
        if not check(all(len(x) == 1 for x in a.values()), "%s: %s's channel has one commitment 0 on each side, signed once"
                     % (name, n)):
            continue
        a = {k: v[0][1].group(1) for k, v in a.items()}
        check(a["h", "own"] == a["m", "signed-other"] and a["m", "own"] == a["h", "signed-other"] and
              a["h", "own"] != a["m", "own"], "%s: %s's channel: the same two transactions on both sides" % (name, n))
        got[n] = (ch, a["h", "own"], a["m", "own"])
    return got


def run(exe, work, rt):
    name = "1 opening"
    w = ChainWorld(exe, work, "open", rt)
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address is a regtest one" % name):
            return
        coin = rt.pay(addr, FUNDED_SAT)
        h = w.host(*tick)
        check(started(h) and h.wait_for(r"wallet-coins count=1 total_sat=%d" % FUNDED_SAT, timeout=30) is not None,
              "%s: the host starts and finds its coin" % name)
        t = D.design2(Terms(w.hkey, 900))
        w.open(h, t)
        check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None, "%s: the lobby opens" % name)
        ms = {n: D.member(w, n, tick) for n in ("m1", "m2", "m3")}
        check(all(started(m) for m in ms.values()), "%s: three members start" % name)
        for m in ms.values():
            w.join(m, t, conditions(max_tree_feerate=5000))   # the ceiling of the channel's fee rate too (C463)
        check(h.wait_for(r"release-held commit0 scope=%s" % t.tag, timeout=240) is not None,
              "%s: every partial signature is in, and the host holds every result back" % name)
        os.kill(ms["m3"].p.pid, signal.SIGSTOP)
        try:
            a = ms["m1"].wait_for(r"chan-open-stored channel=(\w+)", timeout=30)
            # The kill is for an opening stored on BOTH sides (d2-open.md K-M4): the member stores first and its answer is
            # then on its way, and a member killed before the host has stored that answer ends the attempt (OF-5).
            both = a is not None and h.wait_for(r"chan-open-stored channel=%s" % a.group(1), timeout=30) is not None
            if check(both and not has(ms["m3"], r"chan-open-stored") and not has(h, r"sign-outcome"),
                     "%s: m1's channel is stored, m3 has not answered, and nothing is released" % name):
                old = ms["m1"]
                old.p.kill()
                old.exit_code(timeout=10)
                m1 = ms["m1"] = D.member(w, "m1", tick)
                check(started(m1) and m1.wait_for(r"chan-hold scope=%s\w* round=\w+ at=start\b" % t.tag, timeout=30) is not None,
                      "%s: m1, killed and started again, has its signer hold the round's tree again" % name)
                check(m1.wait_for(r"chan-resumed channel=%s own_n=0 other_n=0 " % a.group(1), timeout=30) is not None,
                      "%s: its channel is back with both commitments 0" % name)
                check(not has(m1, r"chan-(opening|open-failed|signed-other|hold-missing|bind-refused)"),
                      "%s: and opens or signs nothing again" % name)
                m1.first = old
        finally:
            os.kill(ms["m3"].p.pid, signal.SIGCONT)
        got = openings(name, h, ms, t.tag)
        check(len(got) == 3 and len({g[0] for g in got.values()}) == 3, "%s: three channels, each its own leaf" % name)
        hold, held = lines(h, r"chan-hold scope=%s\w* round=\w+ at=r4\b" % t.tag), lines(h, r"release-held commit0 .*missing=14\b")
        first, last = lines(h, r"chan-opening "), lines(h, r"chan-open-stored ")
        check(len(hold) == 1 and len(held) == 1 and len(first) == 3 and held[0][0] < hold[0][0] < first[0][0],
              "%s: the host waits for commitment 0, its signer holds the tree once, then it opens" % name)
        end = lines(h, r"sign-outcome scope=%s" % t.tag)
        check(len(last) == 3 and end and last[2][0] < end[0][0], "%s: nothing ends before the third channel is stored" % name)
        cs = [m.group(1) for _, m in lines(h, r"chan-index-reserved c=(\d+) ")]
        check(len(set(cs)) == 3, "%s: three members, three indexes c at the host" % name)
        for ch, own, _ in got.values():
            r = lines(h, r"chan-own-raw channel=%s n=0 hex=(\w+)" % ch)
            if not check(len(r) == 1, "%s: the host's commitment 0 of %s is complete" % (name, ch)):
                continue
            ins, outs = parse_tx(r[0][1].group(1))
            paid = [v for v, s in outs if s != P2A]
            check(len(ins) == 1 and ins[0][0].startswith(ch) and ins[0][1] == 0 and paid == [HOST_SAT] and
                  [v for v, s in outs if s == P2A] == [ANCHOR_SAT],
                  "%s: it spends the leaf %s and pays the host %d of %d sat, the keyless anchor %d, the member 0"
                  % (name, ch, HOST_SAT, LEAF_SAT, ANCHOR_SAT))
        check(h.count(r"chan-terms channel=\w+ .*amount=%d rate=100 " % LEAF_SAT) == 3, "%s: each leaf holds %d sat" % (name, LEAF_SAT))

        name = "3 no funding"
        check(h.wait_for(r"exit-plan-refused-tree scope=%s" % t.tag, timeout=30) is not None,
              "%s: the host's recovery plan is refused, so it signs no funding" % name)
        check(h.wait_for(r"lobby scope=%s role=host state=7" % t.tag, timeout=30) is not None, "%s: the lobby ends Failed" % name)
        for m in ms.values():
            m.wait_for(r"lobby scope=%s role=member state=7" % t.tag, timeout=30)
        check(not has(h, r"broadcast-queued"), "%s: nothing broadcast" % name)
        rt.mine(1)
        check(D.coin_unspent(rt, coin, addr), "%s: the host's coin is unspent" % name)
        every = [h] + [getattr(m, "first", m) for m in ms.values()]
        check(not any(has(p, r"chan-(open-failed|open-refused|drop|failed)") for p in every), "%s: no opening failed" % name)
        check(all(p.count(r"chan-ready-held ") >= 1 for p in every) and not any(has(p, r"kind=1032\b") for p in every),
              "%s: channel_ready is held on both sides: no factory is buried" % name)
        w.stop()

        name = "2 journals"
        for n in ms:
            bs = D.batches(w, n)
            pi = D.of_scope(bs, t.scope, D.REC_PAYOUT_INDEX)
            idx, op, c0 = records(bs, D.REC_CHAN_INDEX), records(bs, REC_OPEN), records(bs, REC_COMMIT0)
            expo = records(bs, D.REC_EXPOSURE)
            if not check(len(pi) == 1 and len(op) == 1 and len(c0) == 1 and len(expo) >= 1 and
                         [f.get(18) for _, f in idx] == [b"\x01", b"\x02"],
                         "%s: %s: one channel, its reservation made and then used" % (name, n)):
                continue
            check(idx[0][0] == expo[0][0] < idx[1][0] == op[0][0] < c0[0][0],
                  "%s: %s: reserved with its partial signatures; used with channel_open; then commitment 0" % (name, n))
            f = op[0][1]
            k = int.from_bytes(f.get(34, b""), "big")
            script = pi[0][2].get(6)
            check(f.get(24) == script and len(f.get(34, b"")) == 4 and k == int.from_bytes(pi[0][2].get(4), "big"),
                  "%s: %s: paid at its record 64 script; K at the same receive index" % (name, n))
            check(f.get(22) not in [f.get(20, b"")[i:i + 33] for i in range(0, 165, 33)], "%s: %s: K is no basepoint" % (name, n))
            if D.WORDS[n][1] is not None:
                xk = KR.bip86(KR.bip39_seed(D.WORDS[n][1]), "regtest", 0, k)[0]
                check(f.get(22) == b"\x02" + xk, "%s: %s: K is its wallet's key at receive index %d (keys_ref.py)" % (name, n, k))
        hb = D.batches(w, "host")
        idx, op = records(hb, D.REC_CHAN_INDEX), records(hb, REC_OPEN)
        first = {f.get(2): i for i, f in idx if f.get(18) == b"\x01"}
        used = {f.get(2): i for i, f in idx if f.get(18) == b"\x02"}
        check(len(first) == 3 and len(op) == 3 and all(first[f.get(2)] < i == used.get(f.get(2)) for i, f in op),
              "%s: the host: each reservation saved before O1, channel_open with its state 2 at O2" % name)
        w.clean(name)

        name = "4 restart"
        m1 = D.member(w, "m1", tick)
        check(started(m1), "%s: m1 starts again" % name)
        check(m1.wait_for(r"chan-hold-missing scope=%s\w* round=\w+ at=start why=lobby" % t.tag, timeout=30) is not None and
              m1.wait_for(r"chan-bind-refused ", timeout=30) is not None, "%s: no lobby, no hold, no signer bound" % name)
        check(m1.wait_for(r"member-payout-wallet opened", timeout=30) is not None,
              "%s: m1's channel was opened, so its payout wallet is opened at the start" % name)
        m1.wait_for(r"$^", timeout=3)
        check(m1.count(r"member-payout-wallet") == 1 and not has(m1, r"payout-index-take"),
              "%s: once, and no index is taken for it" % name)
        check(not has(m1, r"chan-(opening|open-failed|signed-other|resumed)"), "%s: nothing is opened or signed again" % name)
        w.stop()
        w.clean(name)
    finally:
        w.stop()
        kill_all(w.procs)


def main():
    exe, work, bindir = sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = Regtest(bindir, work)
    try:
        run(exe, work, rt)
    finally:
        rt.stop()
    return check.result("program_d2_open_regtest", work)


if __name__ == "__main__":
    sys.exit(main())
