#!/usr/bin/env python3
"""program_solo_factory_regtest: the first real design-2 factory with a solo tree,
at zero balance, whole life (docs/design-2026-12/SOLO-TREE.md section 6, solo-6;
docs/design-2026-12/SOLO-SWITCHES.md). Built on tentative owner decisions
(2026-12-07).

    python3 -I solo_factory_regtest.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR [--until-the-switch]

A host and three members, each a separate gazpacho-test process with its own
signer, on a real Bitcoin Core regtest node. Exits 77 (skipped) when
BITCOIN_BIN_DIR holds no bitcoind. Every fee is 0.1 sat/vB, every channel
1,000,000 sat. Test builds only: a release build refuses term 40 (switch S-A).
No stand-in: neither --test-pay-live nor a test command that opens a channel.

Both cases begin the same way:
  - the three members join a design-2 lobby; the host proposes the solo tree
    (round_propose record 54 = 1, no record 52), every member checks and signs it,
    the channels open inside the round at balance 0, and the host has its recovery
    plan before it signs the funding of exactly 3,001,273 sat;
  - the funding is buried and every party is Live by its own chain view;
  - every process is killed (SIGKILL) and started again on its folder: still Live,
    each channel back at commitment 0, nothing judged, begun or signed again;
  - from there the clock moves with the blocks (regtest_kit.RunClock).

  1 the host stays. Each party gets what its channel says at the end: the members
    their balance, 0, and the host the rest, by the commitments 0 it forces before
    the end date E (HOST-RECOVERY.md). 3,001,273 = 3 x 1,000,000 to the host's own
    outputs + 5 anchors of 240 + 73 of fees. After E no payout can take any of it.
  2 the host stops for good after Live. Nothing spends the funding before E; then
    the distribution transaction pays the members, whoever sends it:
    3,001,273 = 1,000,338 + 1,000,337 + 1,000,337 + 1 anchor of 240 + 21 of fee.
The satoshis are counted by tools/chain-ledger.py from the chain alone, the
funding followed through every spend; an output in no named group fails it.

TODAY (--until-the-switch, as the ctest runs it): no build forms such a factory.
The host still proposes the leaf-pair tree (core/tree/propose.c) and its exit plan
refuses to fund any design-2 tree (RULE-NODE:EXIT_PLAN_BEFORE_FUNDING). With the
option the test passes only when BOTH cases stop at exactly that refusal, by name,
with every signature made, the lobby Failed, nothing broadcast, the host's coin
unspent and every process alive. Any other end fails it, going further too: the
change that opens the switch takes the option out of program/CMakeLists.txt, and
what is above then has to pass. Without the option it fails today, and says the
refusal's name. What comes after the refusal has never run.
"""
import json
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import kill_all  # noqa: E402
import d2_ready_regtest as D  # noqa: E402
import pay_ledger as L  # noqa: E402
import pay_wallet as PW  # noqa: E402
from d2_open_regtest import P2A, lines, parse_tx  # noqa: E402
from lobby import conditions, parse_tlv, started, state, tlv  # noqa: E402
from mine_blocks import mine_blocks  # noqa: E402
from regtest_kit import RunClock  # noqa: E402
from slice1 import ACTIVE, TOOLS, Regtest, Terms, bury, chain_tx, funding_txid, has  # noqa: E402

check = D.check
MEMBERS = ("m1", "m2", "m3")
TICK = ("--test-sign-tick-ms", "100")
TERM_CHANNEL_SAT = 30
REC_ROUND_PROPOSAL = 0x00020004
P_END, P_SPARE_RULE, P_LEAF_FORM, P_SCRIPTS = 24, 52, 54, 64   # messages.md 7.2

CHANNEL_SAT = 1000000
ANCHOR_SAT = 240
TREE_TX_FEE, COMMIT_FEE, DISTRIBUTION_FEE = 17, 13, 21           # 0.1 sat/vB, rounded up
CAPACITY = CHANNEL_SAT + ANCHOR_SAT + COMMIT_FEE                 # c (terms.md 4.2b)
TREE_TXS = 2                                                     # one channel on the root, two a node below it
FUNDING_SAT = 3 * CAPACITY + TREE_TXS * (ANCHOR_SAT + TREE_TX_FEE)
COIN_SAT = 10000000                                              # the open asks 8,003,157 of the host at these terms
LIFE = 252                                                       # with T1's wind-down of 36 blocks: 288

# Every name a refusal on this path can have, in whatever process says it first
REFUSAL = (r"\b(exit-plan-refused\S*|sign-begin-refused\S*|sign-refused\S*|fund-h1-refused|chan-hold-missing|"
           r"chan-open-refused|chan-open-failed|chan-bind-refused|host_recovery_unplanned)")
TODAY = ("host", "exit-plan-refused-tree")
UNTIL = False


class OneNode:
    """What RunClock mines on: the run's one node."""

    def __init__(self, rt):
        self.rt, self.nodes = rt, [rt.node]

    def mine(self, n, address=None):
        return mine_blocks(lambda m, k, to: self.rt.cli(m, str(k), to), n, address or self.rt.miner)

    def tip(self):
        return self.rt.cli("getblockcount")


def terms(hkey):
    t = Terms(hkey, 900, lifetime=LIFE)
    t.outer = tlv(*[(k, CHANNEL_SAT.to_bytes(8, "big") if k == TERM_CHANNEL_SAT else v) for k, v in parse_tlv(t.outer)])
    return D.design2(t)


def proposal(w, who, scope):
    """The records of the last round_propose `who` saved for this lobby (its program stopped)."""
    found = None
    for batch in D.batches(w, who):
        for rtype, rec in batch:
            if rtype != REC_ROUND_PROPOSAL:
                continue
            for v in D.fields(rec).values():
                if len(v) > 300 and scope in v[:38]:
                    found = dict(parse_tlv(v[38:]))
    return found


class Run:
    def __init__(self, exe, work, rt, name, folder):
        self.rt, self.name = rt, name
        self.w = PW.World(exe, work, folder, rt)
        self.clock = RunClock(OneNode(rt))
        self.h, self.ms = None, {}

    def ok(self, cond, what):
        return check(cond, "%s: %s" % (self.name, what))

    def start_host(self):
        self.h = self.clock.add(self.w.host("--test-host-recovery", *TICK, *self.clock.args()))
        return self.h

    def start_member(self, n):
        self.ms[n] = self.clock.add(D.member(self.w, n, TICK + tuple(self.clock.args())))
        return self.ms[n]

    def all(self):
        return [("host", self.h)] + list(self.ms.items())

    def alive(self):
        return [p for _, p in self.all() if p.p.poll() is None]

    def refusal(self):
        """(process, name) of the first refusal said, by the time it was said, or None."""
        first = []
        for who, p in self.all():
            i, m = p.find(REFUSAL)
            if i is not None:
                first.append((p.times[i], who, m.group(1)))
        return min(first)[1:] if first else None

    def to(self, height):
        """Blocks up to `height`, each one seen by every running program before the next (RunClock.mine)."""
        try:
            self.clock.mine(max(0, height - self.clock.net.tip()))
            return True
        except RuntimeError as e:
            return self.ok(False, "every program follows the clock and the blocks (%s)" % e)

    def spender(self, txid, vout):
        return json.loads(self.rt.esplora("/tx/%s/outspend/%d" % (txid, vout)))


def form(r):
    """The lobby formed and the round run, until the funding is sent or something refuses: its txid, or None."""
    addr = r.w.host_address()
    if not r.ok(addr is not None, "the host's first receive address is a regtest one"):
        return None
    script = r.rt.cli("-rpcwallet=miner", "getaddressinfo", addr)["scriptPubKey"]
    if not r.ok(script in PW.scripts("host"), "it is one the host's own words give: the coin goes to nobody else"):
        return None
    r.addr, r.coin = addr, r.rt.pay(addr, COIN_SAT)
    h = r.start_host()
    if not r.ok(started(h) and h.wait_for(r"wallet-coins count=1 total_sat=%d" % COIN_SAT, timeout=30) is not None,
                "the host starts, its recovery engine with it, and finds its coin"):
        return None
    r.t = t = terms(r.w.hkey)
    r.w.open(h, t)
    r.ok(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None, "the design-2 lobby opens")
    for n in MEMBERS:
        r.start_member(n)
    r.ok(all(started(m) for m in r.ms.values()), "three members start")
    for m in r.ms.values():
        r.w.join(m, t, conditions(max_tree_feerate=5000))
    end = time.time() + 300
    while time.time() < end and r.refusal() is None and not has(h, r"broadcast-queued"):
        if len(r.alive()) != 4:
            r.ok(False, "every process runs through the round")
            break
        time.sleep(0.2)
    r.stop = r.refusal()
    if r.stop is not None:
        return None
    return funding_txid(h, t)


def stopped(r):
    """The run ended at a refusal, or nowhere: today's one, and nothing lost by it."""
    if r.stop is None:
        r.ok(False, "the round ends: a funding is sent or a refusal is named")
        return
    who, what = r.stop
    print("REFUSED-BY-A-SWITCH %s: %s at the %s" % (r.name, what, who), flush=True)
    if not UNTIL:
        r.ok(False, "the solo factory is funded (refused by name: %s, at the %s)" % (what, who))
        return
    r.ok(r.stop == TODAY, "the run stops at today's refusal, %s at the %s, and at no other (%s at the %s)"
         % (TODAY[1], TODAY[0], what, who))
    h, t = r.h, r.t
    r.ok(h.wait_for(r"lobby scope=%s role=host state=7" % t.tag, timeout=30) is not None, "the lobby ends Failed")
    r.ok(all(m.wait_for(r"sign-outcome scope=%s .*outcome=1\b" % t.tag, timeout=30) is not None for m in r.ms.values()),
         "every member held its final signatures: the refusal is the funding's, not the round's")
    r.rt.mine(1)
    r.ok(D.coin_unspent(r.rt, r.coin, r.addr), "the host's coin is unspent")
    r.ok(not has(h, r"broadcast-queued"), "nothing is broadcast")
    r.ok(len(r.alive()) == 4, "every process still runs: a refusal, not a crash")
    r.w.stop()
    for who in ("host",) + MEMBERS:
        p = proposal(r.w, who, t.scope)
        r.ok(p is not None and p.get(P_SPARE_RULE) == b"\x01" and P_LEAF_FORM not in p,
             "%s saved a proposal of the leaf-pair tree: record 52 = 1, no record 54" % who)
    r.w.clean(r.name)


def restart_all(r):
    """Every process killed, its journal read, and started again: the factory as it was."""
    r.commit0 = {}
    for _, m in lines(r.h, r"chan-own-raw channel=(\w+) n=0 hex=(\w+)"):
        r.commit0[m.group(1)] = parse_tx(m.group(2))[1]
    r.ok(len(r.commit0) == 3, "the host holds three commitments 0")
    for p in r.alive():
        p.p.kill()
    for _, p in r.all():
        p.exit_code(timeout=10)
    r.script = {}
    forms = {}
    for who in ("host",) + MEMBERS:
        forms[who] = proposal(r.w, who, r.t.scope)
        if who != "host":
            pi = D.of_scope(D.batches(r.w, who), r.t.scope, D.REC_PAYOUT_INDEX)
            r.script[who] = pi[-1][2].get(6) if pi else None
    p = forms["host"]
    if not r.ok(p is not None and all(f is not None and f.get(P_LEAF_FORM) == b"\x01" and P_SPARE_RULE not in f
                                      for f in forms.values()),
                "every party saved the solo tree's proposal: record 54 = 1, no record 52"):
        return False
    r.ends = {who: int.from_bytes(f.get(P_END, b""), "big") for who, f in forms.items()}     # as each party saved it
    r.E = r.ends["host"]
    s = p[P_SCRIPTS]
    r.order = [s[i:i + 34] for i in range(0, len(s), 34)]
    r.ok(sorted(r.order) == sorted(x or b"" for x in r.script.values()) and len(set(r.order)) == 3,
         "record 64 holds the script each member saved, and no other")
    h = r.start_host()
    for n in MEMBERS:
        r.start_member(n)
    if not r.ok(all(started(q) for _, q in r.all()), "every process, killed, starts again"):
        return False
    r.ok(state(h, r.t, "host", ACTIVE, timeout=60) and all(state(m, r.t, "member", ACTIVE, timeout=60) for m in r.ms.values()),
         "the factory is Active again at each")
    r.ok(all(m.wait_for(r"chan-resumed channel=\w+ own_n=0 other_n=0 ", timeout=60) is not None for m in r.ms.values()),
         "each member's channel is back at commitment 0")
    r.ok(r.refusal() is None and not any(has(q, r"sign-begin|fund-report scope=\S+ kind=[234]") for _, q in r.all()),
         "nothing refused, begun, or judged abandoned, dead or late")
    return True


def funded(r, tx):
    """The funding transaction holds its amount; r.change is its other output, (script, sat), and r.fund_fee its fee:
    the ledger starts at the host's coin, since --follow counts the transaction it starts from whole. Neither is taken
    from the chain as it is: the change must be a script the host's own words give, the fee 0.1 sat/vB rounded up."""
    outs = [(o["scriptPubKey"]["hex"], round(o["value"] * 1e8)) for o in tx["vout"]]
    r.ok(outs[0][1] == FUNDING_SAT, "the funding output holds exactly %d sat" % FUNDING_SAT)
    r.change, r.fund_fee = outs[1], COIN_SAT - sum(v for _, v in outs)
    r.ok(len(outs) == 2 and r.fund_fee == (tx["vsize"] + 9) // 10,
         "beside it one output; its fee is %d sat for %d vB: 0.1 sat/vB, rounded up" % (r.fund_fee, tx["vsize"]))
    r.ok(r.change[0] in PW.scripts("host", 1), "that output is the host's change, by its own words")


def ledger(r, label, groups, expect):
    """tools/chain-ledger.py: the host's coin, the funding output followed through every spend, each group's total known.
    `expect` names the fees after the funding; the change and the funding's own fee (funded) are added here.
    (every check passed, what it said, its report)."""
    a = [sys.executable, "-I", os.path.join(TOOLS, "chain-ledger.py"), "--one-server", "--server", r.rt.url,
         "--funding", str(COIN_SAT), "--no-tree", "--follow", "%s:0" % r.funding, "--json"]
    for g, script in list(groups) + [("change", r.change[0])]:
        a += ["--group", "%s=%s" % (g, script)]
    for g, v in list(expect) + [("in", COIN_SAT), ("change", r.change[1])]:
        a += ["--expect", "%s=%d" % (g, v + r.fund_fee if g == "fees" else v)]
    q = subprocess.run(a, capture_output=True, text=True, timeout=300)
    with open(os.path.join(r.w.work, "ledger-%s.txt" % label), "w") as f:
        f.write(q.stdout + q.stderr)
    return q.returncode == 0, q.stderr.strip()[-300:], L.report(q.stdout)


def end_with_host(r):
    host = []
    for ch, outs in r.commit0.items():
        paid = [(v, s) for v, s in outs if s != P2A]
        r.ok(len(paid) == 1 and paid[0][0] == CHANNEL_SAT, "commitment 0 of %s pays the host %d and the member nothing" % (ch, CHANNEL_SAT))
        host += [("host-%s" % ch, s) for _, s in paid]
    ok, err, _ = ledger(r, "host", host, [(g, CHANNEL_SAT) for g, _ in host] +
                     [("anchor", 5 * ANCHOR_SAT), ("fees", TREE_TXS * TREE_TX_FEE + 3 * COMMIT_FEE)])
    r.ok(ok, "every satoshi: %d = 3 x %d to the host, the members their balance of 0, 5 anchors, 73 of fees %s"
         % (FUNDING_SAT, CHANNEL_SAT, err))


def end_without_host(r):
    s = r.spender(r.funding, 0)
    if not r.ok(s.get("spent"), "the funding is spent after the end date, the host gone"):
        return
    tx = chain_tx(r.rt, s["txid"])
    r.ok(tx.get("locktime") == r.E and s["status"]["block_height"] > r.E, "by the distribution: lock time E, mined after it")
    r.ok(len(tx.get("vout", [])) == 4, "it pays the three members and one anchor")
    # With no wallet port for the walk (SOLO-SWITCHES.md row 34) the distribution goes with its anchor-only child, which
    # pays its whole input as fee (exit.md 5.2): no anchor stays, and its 240 sat are fees.
    share, more = divmod(FUNDING_SAT - ANCHOR_SAT - DISTRIBUTION_FEE, 3)
    pay = [share + more, share, share]                          # the first member's has the remainder (exit.md 3.1a)
    ok, err, _ = ledger(r, "members", [("seat-%d" % i, x.hex()) for i, x in enumerate(r.order)],
                     [("seat-%d" % i, v) for i, v in enumerate(pay)] + [("anchor", 0), ("fees", DISTRIBUTION_FEE + ANCHOR_SAT)])
    r.ok(ok, "every satoshi: %d = %d + %d + %d to the members, no anchor left, %d of fees %s"
         % ((FUNDING_SAT,) + tuple(pay) + (DISTRIBUTION_FEE + ANCHOR_SAT, err)))
    r.ok(all(v >= CHANNEL_SAT for v in pay), "no member gets less than its whole channel")


def case(exe, work, rt, name, folder, host_stays):
    r = Run(exe, work, rt, name, folder)
    try:
        r.stop = None
        r.funding = form(r)
        if r.funding is None:
            stopped(r)
            return
        if not r.ok(not UNTIL, "the switch is open: take --until-the-switch out of program/CMakeLists.txt"):
            return
        tx = chain_tx(rt, r.funding)
        r.funding = tx.get("txid", r.funding)
        funded(r, tx)
        if not r.ok(bury(rt, [p for _, p in r.all()], r.t), "it is buried, and every party is Live by its own chain view"):
            return
        if not restart_all(r):
            return
        if not host_stays:
            r.h.p.kill()
            r.h.exit_code(timeout=10)
            if not r.to(r.E - 1):
                return
            r.ok(not r.spender(r.funding, 0).get("spent"), "nothing spends the funding before the end date")
        if not r.to(r.E + 12):
            return
        (end_with_host if host_stays else end_without_host)(r)
        r.ok(len(r.alive()) == (4 if host_stays else 3), "every process still runs")
        r.w.clean(name)
    finally:
        r.w.stop()
        kill_all(r.w.procs)


def main():
    global UNTIL
    a = [x for x in sys.argv[1:] if x != "--until-the-switch"]
    UNTIL = len(a) != len(sys.argv) - 1
    exe, work, bindir = a[0], a[1], a[2] if len(a) > 2 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    # a chain of its own for each case: the first one's clock runs ahead of its blocks' real time
    for name, folder, host_stays in (("1 the host stays", "stays", True), ("2 the host stops", "stops", False)):
        sub = os.path.join(work, folder)
        os.makedirs(sub, exist_ok=True)
        rt = Regtest(bindir, sub)
        try:
            case(exe, sub, rt, name, folder, host_stays)
        finally:
            rt.stop()
    return check.result("program_solo_factory_regtest", work)


if __name__ == "__main__":
    sys.exit(main())
