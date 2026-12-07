#!/usr/bin/env python3
"""program_abort_partials (Slice 1.5 plan, P6e; the program half of S9): the
host's --test-abort-after-partials on the local test chain, every party a
separate gazpacho-test process, the chain a real Bitcoin Core regtest node
(as program_slice1, whose node and Esplora look-alike it uses).

    python3 -I abort_partials.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

Exits 77 (skipped) when BITCOIN_BIN_DIR holds no bitcoind. Every fee is 0.1 sat/vB.
The host holds two coins. Plain coin selection (largest first) would take the
same coin as attempt 1's input 0 again, so the coins alone cannot show H11
(review B of #123, M1): the test build's wallet-plan line names the input the
funding engine required (must=), and the test asserts that attempt 1 required
none and attempt 2 required attempt 1's input 0.

  1. A host with --test-abort-after-partials and four AUTO members (each with
     --test-unfinished-ms, a shortened unfinished deadline). Every member sends
     its partial signatures; the host's node holds all but the last and, at
     the last, does not deliver it: it cancels the round ("test-abort-after-
     partials cancel ... missing=<one participant>"), so round_abort goes to
     every member, and tells the lobby Retry ("... retry").
  2. Attempt 1 is never combined or funded. Each member, its partial
     signatures out, ends it Unfinished (a sign-outcome Retry, not Funding).
  3. Attempt 2 begins with the four members, on a new plan that the funding
     engine required to spend attempt 1's input 0 (H11: attempt 2's
     "wallet-plan ... must=" is attempt 1's "in0="), with a txid of its own.
  4. Its funding F2 is broadcast; on chain its input 0 is that outpoint; once
     buried, the host and every member report the factory Live. The ledger
     (plan 2.9): attempt 1's funding never reaches the node; F2's output 0 is
     the planned factory amount, its change the planned change, its fee the
     planned fee at 0.1 sat/vB; neither of the host's coins is spent by
     anything but F2; the host's wallet then holds the two coins less the
     factory amount and F2's fee, to the satoshi.
  5. Each member's journal holds attempt 1's round_ended Abandoned (after the
     shortened unfinished deadline, which passes before attempt 2's funding is
     mined), then Dead once that funding, which spends attempt 1's input 0, is
     buried (S9 step 3); no other round ends Abandoned or Dead. No member
     signs twice (S9, C-2): its journal holds exposure records for exactly
     two round ids, attempt 1's and attempt 2's, each with one record per
     tier and the same tiers. At the end, nobody reports attempt 1 Funding.
Then S9 step 2's refusal (plan 2.9: "each member refuses any tree on the old
outpoint"), with a host that breaks H11 (--test-abort-reuse-outpoint: after the
same cancel it tells its lobby no partial signature was out, so its funding
engine reuses attempt 1's plan and outpoint):
  6. Every later attempt is proposed on attempt 1's outpoint, and every member
     refuses each with C10's rule (GZ_CHK_C10_BUSY: the outpoint carries an
     unresolved round of its own) and reason 6 (messages.md 7.9, "another round
     touches the same output"), and still once attempt 1 is Abandoned (here
     --test-unfinished-ms 1000: about a second after the abort, while the host
     goes on proposing). C10 comes before C7, so reason 11 (another
     tree on the outpoint, which the plan names) is not what a member gives
     while attempt 1 is unresolved, Unfinished or Abandoned: it refuses every
     tree there, the same one included. Nothing more is signed (each member's
     journal holds attempt 1's exposure only), nothing is funded or broadcast,
     and the host's wallet made one plan only.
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
ROUND_ENDED, EXPOSURE, END_ABANDONED, END_DEAD = 0x0002000e, 0x00020006, 3, 4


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


PLAN = re.compile(r"wallet-plan inputs=(\d+) fee=(\d+) in0=(\S+) must=(\S+) txid=([0-9a-f]{64}) amount=(\d+) "
                  r"vsize=(\d+) change=(\d+)")


def plans_of(h):
    """The host's wallet-plan lines (test build), in order: in0, must, txid (as explorers show them), sats."""
    out = []
    for line in h.lines:
        m = PLAN.search(line)
        if m:
            out.append({"inputs": int(m.group(1)), "fee": int(m.group(2)), "in0": m.group(3), "must": m.group(4),
                        "txid": m.group(5), "amount": int(m.group(6)), "vsize": int(m.group(7)),
                        "change": int(m.group(8))})
    return out


def coin_of(rt, txid, address):
    """The outpoint "txid:vout" and amount of the coin a payment made to the address."""
    tx = rt.cli("getrawtransaction", txid, "1")
    for o in tx["vout"]:
        if o["scriptPubKey"].get("address") == address:
            return "%s:%d" % (txid, o["n"]), round(o["value"] * 1e8)
    return None, 0


def journal(folder, exe):
    """[(type, {field: bytes})] of a stopped member's journal records, read through gazpacho-test
    --test-dump-journal (on regtest: --test-regtest, which the harness's dump_journal does not pass)."""
    r = subprocess.run(unlock_args([exe, "--data-dir", folder, "--role", "member", "--test-regtest", "--no-chain",
                                    "--test-dump-journal"]), capture_output=True, text=True, timeout=120)
    if not check(r.returncode == 0, "the journal of %s is read (%s)" % (os.path.basename(folder), r.stderr.strip()[:120])):
        return []
    out, rec = [], re.compile(r"journal-record .*type=0x([0-9a-fA-F]+)(?: .*hex=([0-9a-f]*))?")
    for line in r.stdout.splitlines():
        m = rec.search(line)
        if m:
            out.append((int(m.group(1), 16), dict(parse_tlv(bytes.fromhex(m.group(2) or "")))))
    return out


def ended(records):
    """{round id hex: [outcomes, in order]} of the round_ended records."""
    out = {}
    for t, f in records:
        if t == ROUND_ENDED and 2 in f and 4 in f:
            out.setdefault(f[2].hex(), []).append(f[4][0])
    return out


def exposures(records):
    """{round id hex: [tiers, in order]} of the exposure records (the partial signatures a member released)."""
    out = {}
    for t, f in records:
        if t == EXPOSURE and 2 in f and 4 in f:
            out.setdefault(f[2].hex(), []).append(f[4][0])
    return out


def abort_partials(exe, work, rt, name="S9 abort after partials"):
    w = slice1.ChainWorld(exe, work, "ap", rt)
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address is a regtest one" % name):
            return
        coins = [coin_of(rt, rt.pay(addr, FUNDED_SAT), addr), coin_of(rt, rt.pay(addr, FUNDED_SAT + 100000), addr)]
        if not check(all(c[0] for c in coins), "%s: the host's two coins are on chain: %s" % (name, coins)):
            return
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
        plans = plans_of(h)
        if not check(len(plans) == 2, "%s: two plans, one per attempt: %s" % (name, plans)):
            return
        p1, p2 = plans
        check(p1["must"] == "none", "%s: attempt 1's plan was required to spend nothing (must=%s)" % (name, p1["must"]))
        # H11 is the engine's requirement, not the selection's choice: plain selection takes the same coin
        check(p2["must"] == p1["in0"] and p2["in0"] == p1["in0"],
              "%s: attempt 2's plan was required to spend attempt 1's input 0, and does (H11): must=%s in0=%s, "
              "attempt 1's in0=%s" % (name, p2["must"], p2["in0"], p1["in0"]))
        check(p1["txid"] != p2["txid"], "%s: attempt 2's funding is another transaction than attempt 1's (%s, %s)"
              % (name, p1["txid"], p2["txid"]))
        check(p1["amount"] == p2["amount"] > 0, "%s: both attempts fund the same factory amount (%d, %d)"
              % (name, p1["amount"], p2["amount"]))

        # 4. Attempt 2 funded, its input 0 that outpoint on chain, buried: Live everywhere.
        f2 = slice1.funding_txid(h, t)
        if not check(f2 is not None, "%s: attempt 2's funding is broadcast" % name):
            return
        check(f2 in (p2["txid"], bytes.fromhex(p2["txid"])[::-1].hex()),
              "%s: the funding broadcast is attempt 2's plan (%s, planned %s)" % (name, f2, p2["txid"]))
        # Attempt 1 is Abandoned at each member (the shortened unfinished deadline) before attempt 2's
        # funding is mined, so that its burial then makes that old record Dead (S9 step 3).
        time.sleep(UNFINISHED_MS / 1000 + 5)
        check(mine_until(rt, members + [h], r"fund-report scope=%s kind=1" % t.tag),
              "%s: once it is buried the host and every member report the factory Live" % name)
        mk = h.mark()
        tx = slice1.chain_tx(rt, f2)
        vin0 = "%s:%d" % (tx["vin"][0]["txid"], tx["vin"][0]["vout"]) if tx else None
        if not check(bool(tx) and tx.get("confirmations", 0) >= 3 and vin0 == p1["in0"],
                     "%s: on chain its input 0 is attempt 1's (%s)" % (name, vin0)):
            return

        # The ledger (plan 2.9): one funding on chain, spending an input of the old plan; the old one never exists.
        check(not slice1.chain_tx(rt, p1["txid"]),   # {}: the node knows it in neither byte order
              "%s: attempt 1's funding %s never reached the node (mempool or chain)" % (name, p1["txid"]))
        spent = ["%s:%d" % (i["txid"], i["vout"]) for i in tx["vin"]]
        own = [c[0] for c in coins]
        check(len(spent) == p2["inputs"] and all(o in own for o in spent),
              "%s: F2 spends only the host's coins, as many as planned: %s" % (name, spent))
        for o in own:
            if o not in spent:
                txid, vout = o.split(":")
                check(rt.cli("gettxout", txid, vout, "true") is not None,
                      "%s: the host's coin %s that F2 does not spend is unspent" % (name, o))
        outs = [round(o["value"] * 1e8) for o in tx["vout"]]
        check(len(outs) == 2 and outs[0] == p2["amount"] and outs[1] == p2["change"],
              "%s: F2 pays the factory amount (output 0) and the planned change, nothing else: %s, planned %d and %d"
              % (name, outs, p2["amount"], p2["change"]))
        fee = sum(c[1] for c in coins if c[0] in spent) - sum(outs)
        check(fee == p2["fee"] and tx["vsize"] * 0.1 <= fee < tx["vsize"] * 0.2 + 2,
              "%s: F2's fee is the planned %d sat for %d vB: 0.1 sat/vB (got %d)" % (name, p2["fee"], tx["vsize"], fee))
        left = sum(c[1] for c in coins) - p2["amount"] - fee
        rt.mine(1)   # the wallet lists its coins again at each new block
        check(h.wait_for(r"wallet-coins count=\d+ total_sat=%d " % left, timeout=60, start=mk) is not None,
              "%s: the host's wallet then holds its two coins less the factory amount and F2's fee: %d sat"
              % (name, left))
        check(all(has(m, r"sign-outcome scope=%s check=%s outcome=1" % (t.tag, second)) for m in members),
              "%s: every member signed attempt 2 to Funding" % name)

        outs = {}
        for n in names:
            m = ms[n].wait_for(r"sign-outcome scope=%s check=%s outcome=(\d+)" % (t.tag, first), timeout=120)
            outs[n] = m.group(1) if m else None
        check(all(v == "2" for v in outs.values()),
              "%s: every member ended attempt 1 Unfinished: Retry, not Funding (%s)" % (name, outs))

        # Nobody, at the end either, reports attempt 1 Funding (outcome 1).
        check(not any(has(p, r"sign-outcome scope=%s check=%s outcome=1" % (t.tag, first)) for p in members + [h]),
              "%s: at the end, neither the host nor any member reports attempt 1 Funding" % name)

        # 5. Each member's journal: attempt 1 Abandoned, then Dead once attempt 2's funding (which spends
        # its input 0) is buried; attempt 2 never either. No member signs twice.
        time.sleep(10)
        w.clean(name)
        for m in members:
            m.stop()
        for n in names:
            recs = journal(os.path.join(w.work, n), exe)
            e = ended(recs)
            old = [r for r, o in e.items() if END_ABANDONED in o]
            check(len(old) == 1 and END_DEAD in e[old[0]] and e[old[0]].index(END_ABANDONED) < e[old[0]].index(END_DEAD),
                  "%s: %s's journal holds attempt 1 Abandoned, then Dead at attempt 2's burial: %s" % (name, n, e))
            check(not any(END_DEAD in o or END_ABANDONED in o for r, o in e.items() if r not in old),
                  "%s: %s ended no other round Abandoned or Dead" % (name, n))
            # S9, C-2: partial signatures released once per round and tier; attempt 2 a round of its own
            x = exposures(recs)
            new = [r for r in x if r not in old]
            check(len(x) == 2 and len(old) == 1 and old[0] in x and len(new) == 1,
                  "%s: %s released partial signatures in exactly two rounds, attempt 1's and another: %s"
                  % (name, n, sorted(x)))
            check(all(len(v) == len(set(v)) for v in x.values()) and len(set(tuple(sorted(v)) for v in x.values())) == 1,
                  "%s: %s released each tier's partial signatures once in each, over the same tiers: %s" % (name, n, x))
    finally:
        w.stop()
        kill_all(w.procs)


REUSE_UNFINISHED_MS = 1000     # --test-unfinished-ms's least value
C10_BUSY, REASON_BUSY = 24, 6   # GZ_CHK_C10_BUSY (core/tree/include/gazpacho/tree.h); messages.md 7.9 reason 6


def reuse_outpoint(exe, work, rt, name="S9 a host that breaks H11"):
    w = slice1.ChainWorld(exe, work, "ro", rt)
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address is a regtest one" % name):
            return
        rt.pay(addr, FUNDED_SAT)
        h = w.host("--test-abort-reuse-outpoint", *tick)
        if not check(started(h) and w.hkey is not None, "%s: the host starts on regtest" % name):
            return
        check(h.wait_for(r"wallet-coins count=1 ", timeout=30) is not None, "%s: its wallet port finds its coin" % name)
        t = slice1.Terms(w.hkey, 900, target=4, minimum=4)
        w.open(h, t)
        names = ("n1", "n2", "n3", "n4")
        # the shortest unfinished deadline: attempt 1 is Abandoned about a second after the abort, while the
        # host goes on proposing on its outpoint (about one attempt per ready window, until it blames)
        ms = {n: w.member(n, "--member-signing", "auto", "--test-unfinished-ms", str(REUSE_UNFINISHED_MS), *tick)
              for n in names}
        check(all(started(m) for m in ms.values()), "%s: four members start" % name)
        for n in names:
            w.join(ms[n], t)
        members = list(ms.values())
        b = h.wait_for(r"sign-begin scope=%s check=(\S+) members=4" % t.tag, timeout=240)
        if not check(b is not None, "%s: attempt 1 begins with the four members" % name):
            return
        first = b.group(1)
        if not check(h.wait_for(r"test-abort-after-partials retry scope=%s check=%s" % (t.tag, first), timeout=120)
                     is not None, "%s: the host cancels attempt 1 at its last partial signatures, Retry" % name):
            return
        t_retry = time.time()
        # 6. Later attempts on the old outpoint: each member refuses each, C10, reason 6. Three each, and one
        # past attempt 1's shortened unfinished deadline, when it is Abandoned and still unresolved.
        late_from = t_retry + REUSE_UNFINISHED_MS / 1000 + 2
        mk = None
        refused = re.compile(r"sign-refused scope=%s check=(?!%s)(\S+) rule=(\d+) reason=(\d+)" % (t.tag, first))
        end = time.time() + 120
        while time.time() < end and not all(m.count(refused.pattern) >= 3 for m in members):
            if mk is None and time.time() >= late_from:
                mk = {n: ms[n].mark() for n in names}   # lines from here on come after attempt 1 is Abandoned
            time.sleep(0.2)
        got = {n: [(x.group(2), x.group(3)) for x in (refused.search(l) for l in ms[n].lines) if x] for n in names}
        check(all(len(v) >= 3 and all(r == (str(C10_BUSY), str(REASON_BUSY)) for r in v) for v in got.values()),
              "%s: every member refuses every later attempt on attempt 1's outpoint: C10, reason 6 (%s)" % (name, got))
        if mk is None:
            time.sleep(max(0, late_from - time.time()))
            mk = {n: ms[n].mark() for n in names}
        late = {n: ms[n].wait_for(refused.pattern, timeout=60, start=mk[n]) for n in names}
        check(all(x is not None and x.group(2) == str(C10_BUSY) and x.group(3) == str(REASON_BUSY) for x in late.values()),
              "%s: and still once attempt 1 is Abandoned (unresolved): C10, reason 6" % name)
        plans = plans_of(h)
        check(len(plans) == 1 and plans[0]["must"] == "none",
              "%s: the host's wallet made one plan only, which later attempts reuse: %s" % (name, plans))
        check(not has(h, r"broadcast-queued") and not any(has(p, r"outcome=1") for p in members + [h]),
              "%s: nothing is funded or broadcast, and nobody reports Funding" % name)
        check(not slice1.chain_tx(rt, plans[0]["txid"]) if plans else False,
              "%s: the plan's funding never reaches the node" % name)
        w.clean(name)
        for m in members:
            m.stop()
        for n in names:
            recs = journal(os.path.join(w.work, n), exe)
            e = ended(recs)
            check(len(e) == 1 and END_ABANDONED in list(e.values())[0] and END_DEAD not in list(e.values())[0],
                  "%s: %s's journal holds attempt 1 Abandoned (unresolved: never Dead here), no other round ended: %s"
                  % (name, n, e))
            x = exposures(recs)
            check(len(x) == 1 and all(len(v) == len(set(v)) for v in x.values()),
                  "%s: %s released partial signatures in attempt 1 only, each tier once: %s" % (name, n, x))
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
        reuse_outpoint(exe, work, rt)
    finally:
        rt.stop()
    return check.result("program_abort_partials", work)


if __name__ == "__main__":
    sys.exit(main())
