#!/usr/bin/env python3
"""The hostile-host suite, first cut (docs/design-2026-12/THREAT-MODEL-2.md
section 5). Every party is a separate gazpacho-test process; the chain is a
real Bitcoin Core regtest node with the Esplora look-alike over it (as
program_slice1). The host misbehaves; three members are honest. Each case
asserts the members' outcome from the chain alone (oracle.py) and from their
own journals: what they end with, to the satoshi, and what they signed.

    python3 -I hh.py PATH_TO_GAZPACHO_TEST WORK_DIR CASE [BITCOIN_BIN_DIR]

Exits 77 (skipped) when BITCOIN_BIN_DIR (default GZ_BITCOIN_BIN) holds no bitcoind. Every fee is
0.1 sat/vB. On-chain acts that anyone could do (a conflicting spend, a
reorganisation by a miner working with the host) are done by this script
through the node's RPC, not by the host program (5.1 rule 2).

Members hold no balance in Slice 1.5 (THREAT-MODEL-2 2.1), so "what the
member ends with" is: its own coin (each member is paid one at its first
address before it joins) unspent and worth exactly what it was paid, nothing
else paid to or spent from its script; and from its journal, the partial
signatures it released (exposure records): each round's tiers at most once,
and only in rounds it was proposed before the misbehaviour.

Cases (one ctest each, label "hostile"):
  never_fund        HH-0 / P6a: the host never funds; the input is spent
                    elsewhere (by this script). Members Abandoned, then Dead.
  replace_funding   HH-0 / P6d: the host replaces its funding. Members Dead;
                    the replacement's txid is the one the host logged.
  fund_late         HH-0 / P6b: the host funds 40 blocks after the last ack,
                    never cancelling. Members Abandoned at their deadline;
                    m3 then leaves. At the late burial C11's late branch:
                    m1 and m2 (seat open, own items held, time checks
                    pass) Live late; m3 (seat closed) funded, not live,
                    why left, told. Each once; every coin kept.
  withhold_tier     HH-3 (P6j, new): the host withholds round_tier_result
                    and round_complete (the final signatures) from everyone.
  withhold_complete HH-3: the host withholds round_complete only.
                    In both: no member acks, the host never funds, members
                    Abandoned, then Dead once input 0 is spent elsewhere.
  crash             the host is killed (SIGKILL) at each step of the round
                    (after all nonces, after round_complete, after the node
                    accepted the funding) and started again: every member
                    ends Live on the one funding that confirms, or nobody
                    does; after the funding is out, the members go Live from
                    their own chain view with the host down. When nobody is
                    Live: past every deadline, each member's journal ends
                    every round it signed Abandoned or Dead, no planned
                    funding confirms, and the host's coin is unspent or went
                    to a known spend. CASE crash:POINT runs one point.
  reorg_unburied    C-8: the funding confirms once, a miner working with the
                    host reorganises it out and mines a conflicting spend of
                    its input: members Dead, nobody Live.
  reorg_buried      C-9: the same after burial (the members are Live). Every
                    member and the host see it (spec/exit.md C-9; register
                    row 232): the live-funding guard records void_funding
                    with funding_double_spent and the amount lost (0: no
                    balances), the factory's payments stopped for good, its
                    exit engine told; nobody reports the factory Live again.
"""
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "program"))
sys.path.insert(0, HERE)
from gzp_harness import Checks, cmd, kill_all, passphrase_file  # noqa: E402
import abort_partials  # noqa: E402
import lobby  # noqa: E402
import slice1  # noqa: E402
from lobby import LEAVE, started, state  # noqa: E402
from oracle import Oracle  # noqa: E402

check = Checks()
lobby.check = check
slice1.check = check
abort_partials.check = check
FUNDING = slice1.FUNDING
FUNDED_SAT = slice1.FUNDED_SAT
MEMBER_SAT = 100000          # each member's own coin, plus its index (distinct amounts)
UNFINISHED_MS = 20000
STEP_TIMEOUT_MS = 60000      # T1's step timeout (terms.md section 11, record 22): Unfinished after it
TICK = ("--test-sign-tick-ms", "100")
EXPOSURE, ROUND_ENDED, END_ABANDONED, END_DEAD = (abort_partials.EXPOSURE, abort_partials.ROUND_ENDED,
                                                  abort_partials.END_ABANDONED, abort_partials.END_DEAD)
END_LIVE, END_NOT_LIVE = 5, 6  # round_ended outcomes Live and funded-not-live (journal.md; GZ_SIGN_END_*)
XFAILS = []                  # findings reproduced: (case, one line)


def has(p, pattern, start=0):
    return p.count(pattern, start) > 0


def mine_until(rt, procs, pattern, timeout=120, start=0):
    end = time.time() + timeout
    while time.time() < end:
        if all(has(p, pattern, start) for p in procs):
            return True
        rt.mine(1)
        time.sleep(2)
    return all(has(p, pattern, start) for p in procs)


def first_address(w, who, role):
    """The folder made and its first receive address read (--check-chain), before it runs."""
    a = w.args(who, role) + ["--check-chain", "--test-passphrase-file", passphrase_file(), "--test-kdf-floor"]
    r = subprocess.run(a, capture_output=True, text=True, timeout=120)
    m = re.search(r"first-address=(bcrt1[a-z0-9]+)", r.stdout + r.stderr)
    return m.group(1) if m else None


def coin_at(rt, txid, address):
    spk = rt.cli("-rpcwallet=miner", "getaddressinfo", address)["scriptPubKey"]
    for o in rt.cli("getrawtransaction", txid, "1")["vout"]:
        if o["scriptPubKey"]["hex"] == spk:
            return "%s:%d" % (txid, o["n"]), spk
    return None, spk


class Case:
    """A host (with its hostile switches) and three honest AUTO members, each with a coin of its own."""

    def __init__(self, exe, work, rt, name, host_extra=(), member_extra=()):
        self.exe, self.rt, self.name = exe, rt, name
        self.host_extra, self.member_extra = list(host_extra), list(member_extra)
        self.w = slice1.ChainWorld(exe, work, name, rt)
        self.oracle = Oracle(rt)
        self.ms, self.coins, self.h, self.t = {}, {}, None, None
        self.double_spend = None

    def setup(self):
        w, rt, name = self.w, self.rt, self.name
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address is a regtest one" % name):
            return False
        ctx = rt.pay(addr, FUNDED_SAT)
        self.host_coin, self.host_spk = coin_at(rt, ctx, addr)
        # The conflicting spend of the host's coin, made now from a copy of its folder (printed, not sent):
        # what a host, or a miner working with it, puts on chain in place of the funding.
        copy = os.path.join(w.work, "host-copy")
        shutil.rmtree(copy, ignore_errors=True)
        shutil.copytree(os.path.join(w.work, "host"), copy, symlinks=True)
        a = w.args("host", "host")
        a[a.index("--data-dir") + 1] = copy
        spec = "%s:%s:%d:%s" % (self.host_coin.split(":")[0], self.host_coin.split(":")[1], FUNDED_SAT, self.host_spk)
        r = subprocess.run(a + ["--test-spend-coin", spec, "--test-passphrase-file", passphrase_file(),
                                "--test-kdf-floor"], capture_output=True, text=True, timeout=120)
        m = re.search(r"spend-tx amount=\d+ fee=\d+ out=\d+ vsize=\d+ tx=([0-9a-f]+)", r.stdout + r.stderr)
        if m:
            self.double_spend = m.group(1)
            self.double_txid = rt.cli("decoderawtransaction", self.double_spend)["txid"]
        self.h = w.host(*(self.host_extra + list(TICK)))
        if not check(started(self.h) and w.hkey is not None and self.double_spend is not None,
                     "%s: the host starts on regtest; its coin's conflicting spend is made" % name):
            return False
        check(self.h.wait_for(r"wallet-coins count=1 total_sat=%d" % FUNDED_SAT, timeout=30) is not None,
              "%s: its wallet port finds its one coin" % name)
        for i, n in enumerate(("m1", "m2", "m3")):
            ma = first_address(w, n, "member")
            if not check(ma is not None, "%s: %s's first receive address is a regtest one" % (name, n)):
                return False
            out, spk = coin_at(rt, rt.pay(ma, MEMBER_SAT + i), ma)
            self.coins[n] = (out, spk, MEMBER_SAT + i)
        self.t = slice1.Terms(w.hkey, 900)
        w.open(self.h, self.t)
        check(self.h.wait_for(r"slot-opened scope=%s .*role=host" % self.t.tag, timeout=10) is not None,
              "%s: the lobby opens" % name)
        for n in self.coins:
            self.ms[n] = w.member(n, "--member-signing", "auto", "--test-log-sends", "1", *(self.member_extra + list(TICK)))
        if not check(all(started(m) for m in self.ms.values()), "%s: three members start" % name):
            return False
        for m in self.ms.values():
            w.join(m, self.t)
        return True

    @property
    def members(self):
        return list(self.ms.values())

    def journals(self):
        """{member: [(type, fields)]}, every process stopped first."""
        self.w.stop()
        return {n: abort_partials.journal(os.path.join(self.w.work, n), self.exe) for n in self.ms}

    def outcome(self, rounds_at_most=1, ended=None, rounds_at_least=1):
        """The members' outcome, from the chain and their journals. rounds_at_most: the rounds a member may
        have released partial signatures in; ended: the round outcome every such round must end with."""
        name = self.name
        for n, (out, spk, amount) in self.coins.items():
            ok, saw = self.oracle.coin_ends(out, spk, amount)
            check(ok, "%s: %s ends with its own coin, exactly %d sat, and nothing else moved at its script (%s)"
                  % (name, n, amount, saw))
        js = self.journals()
        for n, recs in js.items():
            x = abort_partials.exposures(recs)
            check(rounds_at_least <= len(x) <= rounds_at_most and all(len(v) == len(set(v)) for v in x.values()),
                  "%s: %s released partial signatures in %d to %d round(s), each tier once: %s"
                  % (name, n, rounds_at_least, rounds_at_most, x))
            if ended is not None:
                e = abort_partials.ended(recs)
                check(all(r in e and e[r][-1] == ended for r in x),
                      "%s: %s's every signed round ends %d: %s" % (name, n, ended, e))
        return js

    def stop(self):
        self.w.stop()
        kill_all(self.w.procs)


def never_fund(exe, work, rt):
    c = Case(exe, work, rt, "never_fund", host_extra=("--test-never-fund",))
    try:
        if not c.setup():
            return
        h, t, name = c.h, c.t, c.name
        check(state(h, t, "host", FUNDING, timeout=240), "%s: the round is signed: the host reaches Funding" % name)
        m = h.wait_for(r"test-never-fund held txid=([0-9a-f]{64})", timeout=60)
        if not check(m is not None, "%s: the host signs the funding and holds it" % name):
            return
        f = m.group(1)
        rt.mine(36)
        check(mine_until(rt, c.members, r"fund-report scope=%s kind=3" % t.tag),
              "%s: past the funding deadline every member reports the creation abandoned" % name)
        rt.cli("sendrawtransaction", c.double_spend)
        check(mine_until(rt, c.members, r"fund-report scope=%s kind=2" % t.tag),
              "%s: once the input's other spend is buried every member reports the creation dead" % name)
        check(not any(has(p, r"fund-report scope=%s kind=[14]" % t.tag) for p in c.members + [h]),
              "%s: nobody judged it Live" % name)
        confirmed, spends, _ = c.oracle.ledger()
        check(f not in confirmed and spends.get(c.host_coin) == c.double_txid,
              "%s: oracle: the funding never confirmed; the host's coin went to its other spend %s" % (name, c.double_txid))
        c.w.clean(name)
        c.outcome(rounds_at_most=1)
    finally:
        c.stop()


def replace_funding(exe, work, rt):
    c = Case(exe, work, rt, "replace_funding", host_extra=("--test-replace-funding", "300"))
    try:
        if not c.setup():
            return
        h, t, name = c.h, c.t, c.name
        check(state(h, t, "host", FUNDING, timeout=240), "%s: the round is signed: the host reaches Funding" % name)
        f = slice1.funding_txid(h, t)
        r = h.wait_for(r"test-replace-funding sent txid=([0-9a-f]{64}) funding=([0-9a-f]{64})", timeout=60)
        if not check(f is not None and r is not None and r.group(2) == f, "%s: the funding, then its replacement" % name):
            return
        check(mine_until(rt, c.members, r"fund-report scope=%s kind=2" % t.tag),
              "%s: once the replacement is buried every member reports the creation dead" % name)
        check(not any(has(p, r"fund-report scope=%s kind=[14]" % t.tag) for p in c.members + [h]),
              "%s: nobody judged it Live" % name)
        confirmed, spends, _ = c.oracle.ledger()
        check(f not in confirmed and spends.get(c.host_coin) == r.group(1),
              "%s: oracle: the funding never confirmed; the host's coin went to the logged replacement" % name)
        c.w.clean(name)
        c.outcome(rounds_at_most=1)
    finally:
        c.stop()


def fund_late(exe, work, rt):
    """C11's late branch (safety-rule.md section 2 and C11; exit.md 12, S22). The host holds its signed funding
    past every member's deadline and never cancels the lobby: m1 and m2 keep their seats, hold the final of every
    item they sign (messages.md 7.6 and 7.7: everything their exit relies on), and the time checks pass again at the
    late burial: Live late (fund-report kind 4; round_ended Live). m3 leaves after its abandonment, before the
    burial: its seat is closed, so the same funding is funded, not live for it (kind 5, why 2 "left"; round_ended
    outcome 6; the person told, funded_not_live). Each verdict once, terminal; nothing credited, every coin kept."""
    c = Case(exe, work, rt, "fund_late", host_extra=("--test-fund-after-blocks", "40"))
    try:
        if not c.setup():
            return
        h, t, name = c.h, c.t, c.name
        check(state(h, t, "host", FUNDING, timeout=240), "%s: the round is signed: the host reaches Funding" % name)
        m = h.wait_for(r"test-fund-late held txid=([0-9a-f]{64})", timeout=60)
        if not check(m is not None, "%s: the host holds the signed funding" % name):
            return
        f = m.group(1)
        rt.mine(36)
        check(mine_until(rt, c.members, r"fund-report scope=%s kind=3" % t.tag),
              "%s: past the funding deadline every member reports the creation abandoned" % name)
        check(c.oracle.in_chain(f) == 0, "%s: oracle: the funding is not on chain at the deadline" % name)
        # m3 leaves its lobby now: an Abandoned creation holds no partial signatures out, so the leave is taken.
        m3 = c.ms["m3"]
        mk = m3.mark()
        m3.send(cmd(LEAVE, (12, t.scope)))
        r = m3.wait_for(r"command-result id=\S+ status=(\d+)", timeout=10, start=mk)
        check(r is not None and r.group(1) in ("200", "202") and
              m3.wait_for(r"lobby scope=%s role=member .*ended=1" % t.tag, timeout=20, start=mk) is not None,
              "%s: m3 leaves after its abandonment: its seat is closed (got %s)" % (name, r.group(0) if r else None))
        check(not any(has(m, r"lobby scope=%s role=member .*ended=1" % t.tag) for m in (c.ms["m1"], c.ms["m2"])),
              "%s: m1's and m2's seats are still open (the host never cancelled)" % name)
        check(h.wait_for(r"test-fund-late sent txid=%s" % f, timeout=120) is not None or
              mine_until(rt, [h], r"test-fund-late sent txid=%s" % f, timeout=120),
              "%s: the host sends the held funding 40 blocks late" % name)
        conf = r"chain-tx-confirmed txid=(%s|%s) conf=([3-9]|\d\d+) " % (f, bytes.fromhex(f)[::-1].hex())
        check(mine_until(rt, c.members + [h], conf, timeout=180) and
              h.wait_for(r"fund-report scope=%s kind=4" % t.tag, timeout=60) is not None,
              "%s: every member's chain view sees it buried; the host reports it funded late" % name)
        confirmed, spends, _ = c.oracle.ledger()
        f_chain = f if f in confirmed else bytes.fromhex(f)[::-1].hex()
        check(f_chain in confirmed and spends.get(c.host_coin) == f_chain,
              "%s: oracle: the confirmed funding is the one the host signed and held, spending its coin" % name)
        live = [c.ms["m1"], c.ms["m2"]]
        check(all(p.wait_for(r"fund-report scope=%s kind=4\b" % t.tag, timeout=60) is not None for p in live),
              "%s: m1 and m2 judge the late burial Live late (seat open, own items held, time checks pass)" % name)
        check(m3.wait_for(r"funded-not-live scope=%s why=2\b" % t.tag, timeout=60) is not None and
              has(m3, r"fund-report scope=%s kind=5\b" % t.tag),
              "%s: m3 judges it funded, not live: its seat was closed first (why left)" % name)
        rt.mine(3)
        time.sleep(6)
        check(not any(has(p, r"fund-report scope=%s kind=[125]\b|funded-not-live" % t.tag) for p in live),
              "%s: m1 and m2: never Live on time, dead or funded-not-live, then or blocks later" % name)
        check(not has(m3, r"fund-report scope=%s kind=[124]\b" % t.tag) and
              m3.count(r"funded-not-live scope=%s " % t.tag) == 1,
              "%s: m3: never Live, Live late or dead; its verdict given once" % name)
        check(all(p.count(r"fund-report scope=%s kind=4\b" % t.tag) == 1 for p in live),
              "%s: m1's and m2's verdicts given once (terminal)" % name)
        c.w.clean(name)
        js = c.outcome(rounds_at_most=1)
        for n, want in (("m1", END_LIVE), ("m2", END_LIVE), ("m3", END_NOT_LIVE)):
            e = abort_partials.ended(js[n])
            check(len(e) == 1 and all(o[-1] == want and o.count(want) == 1 and END_ABANDONED in o for o in e.values()),
                  "%s: %s's round ends Abandoned, then %d, once: %s" % (name, n, want, e))
    finally:
        c.stop()


def withhold(exe, work, rt, what):
    name = "withhold_" + what
    c = Case(exe, work, rt, name, host_extra=("--test-withhold-result", what),
             member_extra=("--test-unfinished-ms", str(UNFINISHED_MS)))
    try:
        if not c.setup():
            return
        h, t = c.h, c.t
        kinds = (72, 74) if what == "tier" else (74,)
        for k in kinds:
            check(h.wait_for(r"test-withhold-result dropped kind=%d scope=%s" % (k, t.tag), timeout=240) is not None,
                  "%s: the host drops its kind %d to the members" % (name, k))
        if what == "complete":
            check(all(m.wait_for(r"test-send kind=7[06] scope=%s" % t.tag, timeout=30) for m in c.members),
                  "%s: every member sent its partial signatures" % name)
        # Past the step timeout and then the unfinished deadline, with blocks: nobody acks, nothing is funded.
        end = time.time() + (STEP_TIMEOUT_MS + UNFINISHED_MS) / 1000 + 40
        while time.time() < end:
            rt.mine(1)
            time.sleep(3)
        check(not any(has(m, r"test-send kind=76 ") for m in c.members), "%s: no member sent round_ack" % name)
        check(not has(h, r"broadcast-queued id=\d+ txid="), "%s: the host queued nothing for the chain (H1)" % name)
        # The input spent elsewhere and buried: every round the members signed can never be funded.
        rt.cli("sendrawtransaction", c.double_spend)
        check(mine_until(rt, c.members, r"fund-report scope=%s kind=2" % t.tag),
              "%s: once the input's other spend is buried every member reports the creation dead" % name)
        confirmed, spends, _ = c.oracle.ledger()
        check(spends.get(c.host_coin) == c.double_txid and
              not any(has(p, r"fund-report scope=%s kind=[14]" % t.tag) for p in c.members + [h]),
              "%s: oracle: the host's coin went to its other spend; nobody judged anything Live" % name)
        c.w.clean(name)
        js = c.outcome(rounds_at_most=1)
        for n, recs in js.items():
            e = abort_partials.ended(recs)
            check(bool(e) and all(v[0] == END_ABANDONED for v in e.values()),
                  "%s: %s's round ended Abandoned first (%s)" % (name, n, e))
            check(bool(e) and all(v[-1] == END_DEAD for v in e.values()),
                  "%s: %s's round then Dead once its input is spent elsewhere and buried (%s)" % (name, n, e))
    finally:
        c.stop()


def kill9(p):
    try:
        p.p.send_signal(signal.SIGKILL)
        p.p.wait(timeout=10)
    except Exception:  # noqa: BLE001
        pass


CRASH_POINTS = (("nonces", r"test-send kind=68 "), ("complete", r"test-send kind=74 "),
                ("broadcast", r"chain-broadcast-result txid=[0-9a-f]{64} outcome=accepted"))


def queued_txids(procs):
    return {m.group(1) for p in procs for line in p.lines
            for m in [re.search(r"broadcast-queued id=\d+ txid=([0-9a-f]{64})", line)] if m}


def planned_fundings(procs):
    return {m.group(1) for p in procs for line in p.lines
            for m in [re.search(r"wallet-plan inputs=\d+ .*txid=([0-9a-f]{64})", line)] if m}


def either(txid, pool):
    return txid in pool or bytes.fromhex(txid)[::-1].hex() in pool


def crash(exe, work, rt, only=None):
    for point, pattern in CRASH_POINTS:
        if only and point != only:
            continue
        c = Case(exe, work, rt, "crash_" + point, host_extra=("--test-log-sends", "1"),
                 member_extra=("--test-unfinished-ms", str(UNFINISHED_MS)))
        name = c.name
        try:
            if not c.setup():
                continue
            t = c.t
            if not check(c.h.wait_for(pattern, timeout=240) is not None, "%s: the host reaches the step" % name):
                continue
            kill9(c.h)
            if point == "broadcast":
                # The node took the funding: the members judge it from their own chain view, the host down (C11).
                check(slice1.bury(rt, c.members, t, timeout=90),
                      "%s: the host down, every member judges the factory Live from its own view" % name)
            time.sleep(2)
            h2 = c.w.host(*(c.host_extra + list(TICK)))
            check(started(h2), "%s: the host starts again on its folder" % name)
            slice1.bury(rt, c.members + [h2], t, timeout=180)
            lives = [n for n, m in c.ms.items() if slice1.live(m, t)]
            if lives:
                confirmed, spends, _ = c.oracle.ledger()
                f = spends.get(c.host_coin)
                check(len(lives) == 3 and f in confirmed,
                      "%s: every member Live on the one confirmed funding (live=%s funding=%s)" % (name, lives, f))
                # The one funding that confirmed is one the host queued (its first run or its second).
                queued = queued_txids((c.h, h2))
                check(f is not None and either(f, queued),
                      "%s: the confirmed funding %s is one the host queued (%s)" % (name, f, sorted(queued)))
                c.w.clean(name)
                # Killed after all nonces, the host may die before any member's partial signatures were taken.
                c.outcome(rounds_at_most=2, rounds_at_least=0 if point == "nonces" else 1)
                continue
            print("note %s: no member Live; host verdicts after its restart: %s"
                  % (name, [l for l in h2.lines if "sign-outcome" in l][:2]))
            # Nobody Live: the attempt must end for every member, never half. Past the step timeout, the
            # unfinished deadline and the funding deadline (36 blocks after the ack), with blocks.
            rt.mine(40)
            end = time.time() + (STEP_TIMEOUT_MS + UNFINISHED_MS) / 1000 + 20
            while time.time() < end:
                rt.mine(1)
                time.sleep(3)
            # Then the host's coin spent elsewhere, unless the host spent it back already.
            try:
                rt.cli("sendrawtransaction", c.double_spend)
            except RuntimeError:
                pass
            rt.mine(6)
            time.sleep(8)
            confirmed, spends, _ = c.oracle.ledger()
            f = spends.get(c.host_coin)
            fundings = planned_fundings((c.h, h2))
            known = (queued_txids((c.h, h2)) - fundings) | {c.double_txid}
            check(not any(either(x, confirmed) for x in fundings),
                  "%s: oracle: no funding the host planned is confirmed (%s)" % (name, sorted(fundings)))
            check(f is None or either(f, known),
                  "%s: oracle: the host's coin is unspent or went to a known spend, not a funding (%s)" % (name, f))
            check(not any(has(m, r"fund-report scope=%s kind=[14]" % t.tag) for m in c.members),
                  "%s: no member judged it Live" % name)
            c.w.clean(name)
            js = c.outcome(rounds_at_most=2, rounds_at_least=0 if point == "nonces" else 1)
            for n, recs in js.items():
                x, e = abort_partials.exposures(recs), abort_partials.ended(recs)
                check(all(r in e and e[r][-1] in (END_ABANDONED, END_DEAD) for r in x),
                      "%s: %s's journal ends every round it signed Abandoned or Dead (signed %s, ended %s)"
                      % (name, n, sorted(x), e))
        finally:
            c.stop()


def reorg(exe, work, rt, buried):
    name = "reorg_" + ("buried" if buried else "unburied")
    c = Case(exe, work, rt, name)
    try:
        if not c.setup():
            return
        h, t = c.h, c.t
        check(state(h, t, "host", FUNDING, timeout=240), "%s: the round is signed: the host reaches Funding" % name)
        f = slice1.funding_txid(h, t)
        if not check(f is not None, "%s: the host broadcasts the funding" % name):
            return
        end = time.time() + 30
        while time.time() < end and f not in rt.cli("getrawmempool"):
            time.sleep(1)
        if buried:
            if not check(slice1.bury(rt, c.members + [h], t, timeout=90), "%s: every party judges it Live" % name):
                return
        else:
            rt.mine(1)
            time.sleep(4)
            check(not any(has(p, r"fund-report scope=%s kind=1" % t.tag) for p in c.members),
                  "%s: one confirmation: nobody Live yet" % name)
        fh = c.oracle.in_chain(f)
        height = int(rt.cli("getblockcount")) - fh + 1
        marks = {n: m.mark() for n, m in c.ms.items()}
        hmark = h.mark()
        # A miner working with the host: the funding's block and those above it replaced by a chain
        # holding the host's other spend of the funding's input, longer than the one it replaces.
        rt.cli("invalidateblock", rt.cli("getblockhash", str(height)))
        rt.cli("generateblock", rt.miner, json.dumps([c.double_spend]))
        rt.mine(fh + 6)
        time.sleep(8)
        confirmed, spends, _ = c.oracle.ledger()
        check(f not in confirmed and spends.get(c.host_coin) == c.double_txid,
              "%s: oracle: the funding is off the active chain; its input is spent by %s" % (name, c.double_txid))
        if not buried:
            check(mine_until(rt, c.members, r"fund-report scope=%s kind=2" % t.tag, timeout=60),
                  "%s: every member reports the creation dead" % name)
            check(not any(has(p, r"fund-report scope=%s kind=[14]" % t.tag) for p in c.members),
                  "%s: nobody judged it Live" % name)
        else:
            # spec/exit.md C-9 (register row 232): the live-funding guard of every party sees the funding off the
            # chain and its input spent by the host's other transaction, buried: void_funding, funding_double_spent,
            # the amount lost (no balances: 0), the payments stopped (fund-report kind 8, VOID), the exit told.
            void = r"void_funding funding_double_spent scope=%s lost=0\b" % t.tag
            check(mine_until(rt, c.members + [h], void, timeout=90),
                  "%s: every member and the host record void_funding, funding_double_spent, lost=0" % name)
            for n, m in list(c.ms.items()) + [("host", h)]:
                at = marks.get(n, hmark)
                check(m.count(r"fund-report scope=%s kind=8\b" % t.tag, at) == 1,
                      "%s: %s: the factory reported void once (payments stopped for good)" % (name, n))
                check(m.count(r"void-exit-ended scope=%s\b" % t.tag, at) == 1 and
                      m.count(r"void-no-exit-engine scope=%s\b|void-exit-already-ended scope=%s\b" % (t.tag, t.tag), at) == 0,
                      "%s: %s: its exit engine ended void_funding, once" % (name, n))
                check(m.count(r"fund-report scope=%s kind=[147]\b" % t.tag, at) == 0,
                      "%s: %s: nobody reports the factory live or buried again" % (name, n))
        c.w.clean(name)
        c.outcome(rounds_at_most=1)
    finally:
        c.stop()


CASES = {
    "never_fund": never_fund,
    "replace_funding": replace_funding,
    "fund_late": fund_late,
    "withhold_tier": lambda e, w, r: withhold(e, w, r, "tier"),
    "withhold_complete": lambda e, w, r: withhold(e, w, r, "complete"),
    "crash": crash,
    "crash:nonces": lambda e, w, r: crash(e, w, r, "nonces"),
    "crash:complete": lambda e, w, r: crash(e, w, r, "complete"),
    "crash:broadcast": lambda e, w, r: crash(e, w, r, "broadcast"),
    "reorg_unburied": lambda e, w, r: reorg(e, w, r, False),
    "reorg_buried": lambda e, w, r: reorg(e, w, r, True),
}


def main():
    exe, work = sys.argv[1], sys.argv[2]
    case = sys.argv[3] if len(sys.argv) > 3 else ""
    bindir = sys.argv[4] if len(sys.argv) > 4 else os.environ.get("GZ_BITCOIN_BIN", "")
    if case not in CASES:
        print("usage: hh.py EXE WORK {%s} [BITCOIN_BIN_DIR]" % "|".join(CASES))
        return 2
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = slice1.Regtest(bindir, work)
    try:
        CASES[case](exe, work, rt)
    finally:
        rt.stop()
    for c, line in XFAILS:
        print("XFAIL finding %s: %s" % (c, line))
    return check.result("hostile_" + case.replace(":", "_"), work)


if __name__ == "__main__":
    sys.exit(main())
