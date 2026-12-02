#!/usr/bin/env python3
"""program_withhold_ack (Slice 1.5 plan, P6f; the program half of S10 part 2):
a member's --test-withhold-ack on the local test chain, every party a
separate gazpacho-test process, the chain a real Bitcoin Core regtest node
(as program_slice1, whose node and Esplora look-alike it uses).

    python3 -I withhold_ack.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

Exits 77 (skipped) when BITCOIN_BIN_DIR holds no bitcoind. Every fee is 0.1 sat/vB.

  1. A host and four AUTO members (terms: target 4, minimum 3); m1 runs with
     --test-withhold-ack. The round is signed: m1 sends its partial
     signatures, and its round_ack is dropped ("test-withhold-ack dropped").
  2. The host never funds that attempt (H1: an ack is missing): nothing is
     broadcast before its next attempt begins.
  3. The host starts again without m1 (sign-begin members=3) on a new plan
     (a second wallet-plan: a new funding outpoint, H11), funds it, and once
     it is buried m2, m3, m4 and the host report the factory Live; m1 never
     does and never watches the new funding.
Every process is checked for no node-error, repair or fatal line.
"""
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, kill_all, unlock_args  # noqa: E402
import lobby  # noqa: E402
import slice1  # noqa: E402
from lobby import parse_tlv, started  # noqa: E402

check = Checks()
lobby.check = check
slice1.check = check
FUNDED_SAT = slice1.FUNDED_SAT
ROUND_ENDED, END_ABANDONED, END_DEAD, END_LIVE = 0x0002000e, 3, 4, 5


def has(p, pattern):
    return p.count(pattern) > 0


def mine_until(rt, procs, pattern, timeout=90):
    end = time.time() + timeout
    while time.time() < end:
        if all(has(p, pattern) for p in procs):
            return True
        rt.mine(1)
        time.sleep(2)
    return all(has(p, pattern) for p in procs)


def either(txid):
    return "(?:%s|%s)" % (txid, bytes.fromhex(txid)[::-1].hex())


def ended(folder, exe):
    """{round id hex: [outcomes, in order]} of the round_ended records in a stopped member's journal
    (gazpacho-test --test-dump-journal, with --test-regtest)."""
    r = subprocess.run(unlock_args([exe, "--data-dir", folder, "--role", "member", "--test-regtest", "--no-chain",
                                    "--test-dump-journal"]), capture_output=True, text=True, timeout=120)
    if not check(r.returncode == 0, "the journal of %s is read (%s)" % (os.path.basename(folder), r.stderr.strip()[:120])):
        return {}
    out, rec = {}, re.compile(r"journal-record .*type=0x([0-9a-fA-F]+)(?: .*hex=([0-9a-f]*))?")
    for line in r.stdout.splitlines():
        m = rec.search(line)
        if not m or int(m.group(1), 16) != ROUND_ENDED:
            continue
        f = dict(parse_tlv(bytes.fromhex(m.group(2) or "")))
        if 2 in f and 4 in f:
            out.setdefault(f[2].hex(), []).append(f[4][0])
    return out


def withhold(exe, work, rt, name="S10b ack withheld"):
    w = slice1.ChainWorld(exe, work, "wa", rt)
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address is a regtest one" % name):
            return
        rt.pay(addr, FUNDED_SAT)
        h = w.host(*tick)
        if not check(started(h) and w.hkey is not None, "%s: the host starts on regtest" % name):
            return
        check(h.wait_for(r"wallet-coins count=1 total_sat=%d" % FUNDED_SAT, timeout=30) is not None,
              "%s: its wallet port finds its one coin" % name)
        t = slice1.Terms(w.hkey, 900, target=4, minimum=3)
        w.open(h, t)
        check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None, "%s: the lobby opens" % name)
        ms = {"m1": w.member("m1", "--member-signing", "auto", "--test-withhold-ack", *tick)}
        for n in ("m2", "m3", "m4"):
            ms[n] = w.member(n, "--member-signing", "auto", *tick)
        check(all(started(m) for m in ms.values()), "%s: four members start" % name)
        for n in ("m1", "m2", "m3", "m4"):
            w.join(ms[n], t)

        # 1. m1 signs, its ack is dropped.
        check(h.wait_for(r"sign-begin scope=%s .*members=4" % t.tag, timeout=240) is not None,
              "%s: the first attempt has the four members" % name)
        check(ms["m1"].wait_for(r"test-withhold-ack dropped scope=%s" % t.tag, timeout=120) is not None,
              "%s: m1 signs and its round_ack is dropped" % name)

        # 2 and 3. Not funded; again without m1, on a new plan.
        mk = h.wait_for(r"sign-begin scope=%s .*members=3" % t.tag, timeout=300)
        if not check(mk is not None, "%s: the host starts again with three members" % name):
            return
        second = h.index_of(r"sign-begin scope=%s .*members=3" % t.tag, timeout=1)
        first_q = h.index_of(r"broadcast-queued id=\d+ txid=", timeout=1)
        check(first_q is None or first_q > second, "%s: nothing was broadcast for the first attempt" % name)
        f = slice1.funding_txid(h, t)
        if not check(f is not None, "%s: the second attempt's funding is broadcast" % name):
            return
        check(h.count(r"wallet-plan inputs=") >= 2, "%s: on a new plan (a new funding outpoint, H11)" % name)
        others = [ms[n] for n in ("m2", "m3", "m4")]
        check(mine_until(rt, others + [h], r"fund-report scope=%s kind=1" % t.tag),
              "%s: once it is buried m2, m3, m4 and the host report the factory Live" % name)
        check(not has(ms["m1"], r"fund-report scope=%s kind=1" % t.tag) and
              not has(ms["m1"], r"watch-tx txid=%s" % either(f)),
              "%s: m1 is not in it: never Live, never watching the new funding" % name)
        # After #122/#124: each member that acked attempt 1 ends it Dead (attempt 2's funding spends its input 0)
        # or Abandoned, and attempt 2 Live, in its journal.
        rt.mine(3)
        time.sleep(10)
        w.clean(name)
        for m in ms.values():
            m.stop()
        for n in ("m2", "m3", "m4"):
            e = ended(os.path.join(w.work, n), exe)
            live = [o for o in e.values() if END_LIVE in o]
            old = [o for o in e.values() if END_LIVE not in o]
            check(len(live) == 1 and len(old) == 1 and (END_DEAD in old[0] or END_ABANDONED in old[0]),
                  "%s: %s's journal: attempt 2 Live, attempt 1 Dead or Abandoned (%s)" % (name, n, e))
            print("note %s: %s round_ended outcomes by round: %s" % (name, n, list(e.values())))
        e = ended(os.path.join(w.work, "m1"), exe)
        check(not any(END_LIVE in o for o in e.values()), "%s: m1 has no round Live (%s)" % (name, e))
    finally:
        w.stop()
        kill_all(w.procs)


def main():
    exe, work = sys.argv[1], sys.argv[2]
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = slice1.Regtest(bindir, work)
    try:
        withhold(exe, work, rt)
    finally:
        rt.stop()
    return check.result("program_withhold_ack", work)


if __name__ == "__main__":
    sys.exit(main())
