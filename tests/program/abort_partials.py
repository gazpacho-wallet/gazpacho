#!/usr/bin/env python3
"""program_abort_partials (Slice 1.5 plan, P6e; the program half of S9): the
host's --test-abort-after-partials on the local test chain, every party a
separate gazpacho-test process, the chain a real Bitcoin Core regtest node
(as program_slice1, whose node and Esplora look-alike it uses).

    python3 -I abort_partials.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

Exits 77 (skipped) when BITCOIN_BIN_DIR holds no bitcoind. Every fee is 0.1 sat/vB.
The host holds two coins, so that H11 (the next plan spends the old plan's
input 0) is a choice the wallet could get wrong, not the only coin it has.

  1. A host with --test-abort-after-partials and four AUTO members (each with
     --test-unfinished-ms, a shortened unfinished deadline). Every member sends
     its partial signatures; the host's node holds all but the last and, at
     the last, does not deliver it: it cancels the round ("test-abort-after-
     partials cancel ... missing=<one participant>"), so round_abort goes to
     every member, and tells the lobby Retry ("... retry").
  2. Attempt 1 is never combined or funded. Each member, its partial
     signatures out, ends it Unfinished (a sign-outcome Retry, not Funding).
  3. Attempt 2 begins with the four members, on a new plan whose input 0 is
     attempt 1's input 0 (H11, both "wallet-plan ... in0=" lines).
  4. Its funding F2 is broadcast; on chain its input 0 is that outpoint; once
     buried, the host and every member report the factory Live.
  5. Each member's journal holds attempt 1's round_ended Abandoned (after the
     shortened unfinished deadline, which passes before attempt 2's funding is
     mined), then Dead once that funding, which spends attempt 1's input 0, is
     buried (S9 step 3); no other round ends Abandoned or Dead.
Members refusing a round on attempt 1's outpoint (H11 at the member, reason 6)
is not reached here: a host that follows H11 never proposes one. It is the
member's own check (#122, #124), with its unit tests there.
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
UNFINISHED_MS = 20000
ROUND_ENDED, END_ABANDONED, END_DEAD = 0x0002000e, 3, 4


def has(p, pattern, start=0):
    return p.count(pattern, start) > 0


def mine_until(rt, procs, pattern, timeout=90):
    end = time.time() + timeout
    while time.time() < end:
        if all(has(p, pattern) for p in procs):
            return True
        rt.mine(1)
        time.sleep(2)
    return all(has(p, pattern) for p in procs)


def ended(folder, exe):
    """{round id hex: [outcomes, in order]} of the round_ended records in a stopped member's journal,
    read through gazpacho-test --test-dump-journal (on regtest: --test-regtest, which the harness's
    dump_journal does not pass)."""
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


def abort_partials(exe, work, rt, name="S9 abort after partials"):
    w = slice1.ChainWorld(exe, work, "ap", rt)
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address is a regtest one" % name):
            return
        rt.pay(addr, FUNDED_SAT)
        rt.pay(addr, FUNDED_SAT + 100000)
        h = w.host("--test-abort-after-partials", *tick)
        if not check(started(h) and w.hkey is not None, "%s: the host starts on regtest" % name):
            return
        check(h.wait_for(r"wallet-coins count=2 ", timeout=30) is not None, "%s: its wallet port finds its two coins" % name)
        t = slice1.Terms(w.hkey, 900, target=4, minimum=4)
        w.open(h, t)
        check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None, "%s: the lobby opens" % name)
        names = ("m1", "m2", "m3", "m4")
        ms = {n: w.member(n, "--member-signing", "auto", "--test-unfinished-ms", str(UNFINISHED_MS), *tick)
              for n in names}
        check(all(started(m) for m in ms.values()), "%s: four members start" % name)
        for n in names:
            w.join(ms[n], t)
        members = list(ms.values())

        # 1. The cancel at the last partial signatures, and Retry to the lobby.
        b = h.wait_for(r"sign-begin scope=%s check=(\S+) members=4" % t.tag, timeout=240)
        if not check(b is not None, "%s: attempt 1 begins with the four members" % name):
            return
        first = b.group(1)
        c = h.wait_for(r"test-abort-after-partials cancel scope=%s missing=(\d+)" % t.tag, timeout=120)
        if not check(c is not None, "%s: the host's node cancels attempt 1 at its last partial signatures" % name):
            return
        miss = int(c.group(1))
        check(miss != 0 and miss & (miss - 1) == 0,
              "%s: exactly one participant's partial signatures were still to come (missing=%d)" % (name, miss))
        check(h.wait_for(r"test-abort-after-partials retry scope=%s check=%s" % (t.tag, first), timeout=10) is not None,
              "%s: and tells the host's lobby Retry" % name)

        # 2. Attempt 1: never combined or funded; every member Unfinished (Retry, not Funding).
        # (The members' outcomes for attempt 1 are read at the end: a member may report it after
        # attempt 2 has begun; the order is not S9's question.)
        check(not has(h, r"sign-outcome scope=%s check=%s outcome=1" % (t.tag, first)),
              "%s: the host never completes attempt 1" % name)

        # 3. Attempt 2, the same four, on a plan whose input 0 is attempt 1's (H11).
        b2 = h.wait_for(r"sign-begin scope=%s check=(?!%s)(\S+) members=4" % (t.tag, first), timeout=240)
        if not check(b2 is not None, "%s: attempt 2 begins with the four members" % name):
            return
        second = b2.group(1)
        plans = [m.group(1) for m in (re.search(r"wallet-plan inputs=\d+ fee=\d+ in0=(\S+)", l) for l in h.lines) if m]
        check(len(plans) >= 2 and plans[0] == plans[1],
              "%s: attempt 2's plan spends attempt 1's input 0 (H11): %s" % (name, plans[:2]))

        # 4. Attempt 2 funded, its input 0 that outpoint on chain, buried: Live everywhere.
        f2 = slice1.funding_txid(h, t)
        if not check(f2 is not None, "%s: attempt 2's funding is broadcast" % name):
            return
        # Attempt 1 is Abandoned at each member (the shortened unfinished deadline) before attempt 2's
        # funding is mined, so that its burial then makes that old record Dead (S9 step 3).
        time.sleep(UNFINISHED_MS / 1000 + 5)
        check(mine_until(rt, members + [h], r"fund-report scope=%s kind=1" % t.tag),
              "%s: once it is buried the host and every member report the factory Live" % name)
        tx = slice1.chain_tx(rt, f2)
        vin0 = "%s:%d" % (tx["vin"][0]["txid"], tx["vin"][0]["vout"]) if tx else None
        check(tx.get("confirmations", 0) >= 3 and plans and vin0 == plans[0],
              "%s: on chain its input 0 is attempt 1's (%s)" % (name, vin0))
        check(all(has(m, r"sign-outcome scope=%s check=%s outcome=1" % (t.tag, second)) for m in members),
              "%s: every member signed attempt 2 to Funding" % name)

        outs = {}
        for n in names:
            m = ms[n].wait_for(r"sign-outcome scope=%s check=%s outcome=(\d+)" % (t.tag, first), timeout=120)
            outs[n] = m.group(1) if m else None
        check(all(v == "2" for v in outs.values()),
              "%s: every member ended attempt 1 Unfinished: Retry, not Funding (%s)" % (name, outs))

        # 5. Each member's journal: attempt 1 Abandoned, then Dead once attempt 2's funding (which spends
        # its input 0) is buried; attempt 2 never either.
        time.sleep(10)
        w.clean(name)
        for m in members:
            m.stop()
        for n in names:
            e = ended(os.path.join(w.work, n), exe)
            old = [o for o in e.values() if END_ABANDONED in o]
            check(len(old) == 1 and END_DEAD in old[0] and old[0].index(END_ABANDONED) < old[0].index(END_DEAD),
                  "%s: %s's journal holds attempt 1 Abandoned, then Dead at attempt 2's burial: %s" % (name, n, e))
            check(not any(END_DEAD in o or END_ABANDONED in o for o in e.values() if o is not (old[0] if old else None)),
                  "%s: %s ended no other round Abandoned or Dead" % (name, n))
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
        abort_partials(exe, work, rt)
    finally:
        rt.stop()
    return check.result("program_abort_partials", work)


if __name__ == "__main__":
    sys.exit(main())
