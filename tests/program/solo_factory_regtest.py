#!/usr/bin/env python3
"""program_solo_factory_stays_regtest and program_solo_factory_gone_regtest: the first real design-2 factory with a solo tree,
at zero balance, whole life (docs/design-2026-12/SOLO-TREE.md section 6, solo-6;
docs/design-2026-12/SOLO-SWITCHES.md). Built on tentative owner decisions
(2026-12-07).

    python3 -I solo_factory_regtest.py PATH_TO_GAZPACHO_TEST_SOLO WORK_DIR [BITCOIN_BIN_DIR]
                                       --ending=stays | --ending=gone
                                       [--release-libs PATH_TO_GAZPACHO_TEST] [--release PATH_TO_GAZPACHO]

Each of its two endings (cases 1 and 2 below) is a ctest of its own, so that each is well under its time limit.

A host and three members, each a separate process of the solo test program (the
test build of the solo tree, the one program that forms one: SOLO-SWITCHES.md 7,
D-switch1-3 (b)) with its own signer, on a real Bitcoin Core regtest node. Exits 77 (skipped) when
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

Each member's own wallet (SOLO-SWITCHES.md 10): its script in record 64 is the one
its own words give at the index its wallet took; after the restart its payout
wallet opens again and takes no index; with the host gone its wallet held nothing
before E and holds one coin of exactly its share once the distribution is buried;
with the host there it holds nothing. How each member's walk ended is said by name.
(Item 4, the wallet spending that coin, is not asserted: the member's program has
no send yet.)

Last, the folders this run made are copied and given to the program people install
and to the test program over the libraries people install (release_refuses): both
refuse, and no record is added to the journal.

A refusal anywhere on the way fails the test, and it says the refusal's name and
whose it was. Until the switch this test passed only at the refusal of that day
(exit-plan-refused-tree at the host, under an option that went with the switch).
"""
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import dump_journal, kill_all, unlock_args  # noqa: E402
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
        self.h, self.ms, self.sent, self.never = None, {}, set(), set()

    def ok(self, cond, what):
        return check(cond, "%s: %s" % (self.name, what))

    def start_host(self):
        self.h = self.clock.add(self.w.host("--test-host-recovery", *TICK, *self.clock.args()))
        return self.h

    def start_member(self, n):
        self.ms[n] = self.clock.add(D.member(self.w, n, TICK + tuple(self.clock.args())))
        self.stays_open(n)
        return self.ms[n]

    def stays_open(self, n):
        """Member n told at its first start, by its own API, never to lock itself, as a test network allows. Nobody uses
        these wallets, a run is longer than the 900 s after which such a one locks itself (local-api.md 4.10), and a
        locked member follows no block and is paid nothing. It is saved: a later start keeps it (no_idle_lock)."""
        if n not in self.never:
            self.never.add(n)
            ok, said = PW.no_idle_lock(self.w.ports[n])
            self.ok(ok, "%s's wallet is told by its own API never to lock itself, and saves it (%s)" % (n, said))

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

    def settle(self):
        """Every transaction a program has handed to its chain worker so far is at the node (or was given its time,
        once): the next block is then mined over what the programs sent for it. Without this a step of the host's
        recovery sent on block h can miss block h + 1 by a race with this test's own mining, and the rule then gives
        it a keyless child that spends its anchor (core/exit/exit_hostrec.c, D-hostrec-7: "a block late"): the
        anchors left would follow the race, not the rule. For the same reason every running program has first read
        the present block to its end ("chain-tip-synced"): the clock moves before each block (RunClock), and a host
        that starts its recovery on a block it is still reading, its clock already the next block's, holds its own
        date a block past its tip and gives the first step that child."""
        tip = self.clock.net.tip()
        for p in self.alive():
            # anywhere in what it said: any number of lines can have come since; and the whole height, 12 is not 128
            if p.wait_for(r"chain-tip-synced height=%d\b" % tip, timeout=60) is None:
                raise RuntimeError("%s did not read block %d to its end" % (p.name, tip))
        # and has acted on it: what it sends for a block it queues just after that line, so each program answers one
        # more command first (the clock where it is): its answer comes after the work that was before it
        self.clock.forward(0)
        for _, p in self.all():
            for _, m in lines(p, r"broadcast-queued id=\d+ txid=([0-9a-f]{64})"):
                txid = m.group(1)
                if txid in self.sent:
                    continue
                end = time.time() + 20
                while not chain_tx(self.rt, txid) and time.time() < end and p.p.poll() is None:
                    time.sleep(0.05)
                self.sent.add(txid)

    def to(self, height):
        """Blocks up to `height`, each one seen by every running program before the next (RunClock.mine), and mined
        over what the programs sent on the one before (settle)."""
        try:
            while self.clock.net.tip() < height:
                self.settle()
                self.clock.mine(1)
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
    """The run ended at a refusal, or nowhere: said by name, and failed."""
    if r.stop is None:
        r.ok(False, "the round ends: a funding is sent or a refusal is named")
        return
    who, what = r.stop
    print("REFUSED %s: %s at the %s" % (r.name, what, who), flush=True)
    r.ok(False, "the solo factory is funded (refused by name: %s, at the %s)" % (what, who))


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
    # outcome 5: the folders as they are while the factory is Live (nothing runs), kept for release_refuses
    for who in ("host", "m1"):
        shutil.rmtree(os.path.join(r.w.work, "live-" + who), ignore_errors=True)
        copy_folder(os.path.join(r.w.work, who), os.path.join(r.w.work, "live-" + who))
    r.script, r.index = {}, {}
    forms = {}
    for who in ("host",) + MEMBERS:
        forms[who] = proposal(r.w, who, r.t.scope)
        if who != "host":
            pi = D.of_scope(D.batches(r.w, who), r.t.scope, D.REC_PAYOUT_INDEX)
            r.script[who] = pi[-1][2].get(6) if pi else None
            r.index[who] = int.from_bytes(pi[-1][2].get(4, b""), "big") if pi else None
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
    # SOLO-SWITCHES.md 10, item 1: the script worked out here from the member's own words and the index its wallet
    # gave, not read from the journal (m3's words are its program's own: its script is the one it saved)
    for who in MEMBERS:
        words = D.WORDS[who][1]
        if words is not None and r.index.get(who) is not None:
            exp = D.KR.bip86(D.KR.bip39_seed(words), "regtest", 0, r.index[who])[2]
            r.ok(r.script[who] == exp and exp in r.order,
                 "%s's script in record 64 is its own wallet's receive script at index %d (keys_ref.py)" % (who, r.index[who]))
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
    # SOLO-SWITCHES.md 10, item 3 (row 35): after the restart each member's payout wallet is open again, and no
    # index is taken in this run
    r.ok(all(m.wait_for(r"member-payout-wallet opened", timeout=60) is not None for m in r.ms.values())
         and not any(has(m, r"payout-index-take") for m in r.ms.values()),
         "each member's payout wallet opens again after the restart, and takes no index")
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


def wallet_total(m):
    """The member's wallet total as its program last counted it (wallet-coins), or None."""
    got = lines(m, r"wallet-coins count=(\d+) total_sat=(\d+) lookups-failed=0")
    return (int(got[-1][1].group(1)), int(got[-1][1].group(2))) if got else None


def walks_ended(r, paid):
    """How each member's walk ended, by name: its exit ended once; with the host gone by the payout it sent or saw
    (its own share), with the host there by the host's commitment 0 on its channel and no payout."""
    for who, m in r.ms.items():
        r.ok(m.wait_for(r"node-log exit_ended scope=", timeout=60) is not None and m.count(r"node-log exit_ended scope=") == 1,
             "%s's exit ended, once" % who)
        if paid is None:
            r.ok(has(m, r"chan-spent channel=\w+ what=close-host n=0 ") and not has(m, r"kind=payout_sent"),
                 "%s's walk ended by the host's commitment 0 on its channel; it sent no payout" % who)
        else:
            r.ok(has(m, r"kind=payout_sent who=the_app rule=exit_procedure .* amount=%d " % paid[who]),
                 "%s's walk ended by the distribution: its share, %d sat" % (who, paid[who]))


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
    walks_ended(r, None)
    # SOLO-SWITCHES.md 10: with the host there each member's balance is 0 and its wallet's total does not change
    r.ok(all(wallet_total(m) == (0, 0) for m in r.ms.values()), "each member's own wallet holds nothing, as before")


def end_without_host(r):
    """The end with the host gone, by the chain alone: the distribution, every satoshi of it. What each seat was paid, in
    the seats' order, or None when the funding is not spent. Of the members' programs it asks nothing."""
    s = r.spender(r.funding, 0)
    if not r.ok(s.get("spent"), "the funding is spent after the end date, the host gone"):
        return None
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
    return pay


def wallets_without_host(r, pay):
    """The same end in each member's own program: how its walk ended, and its own wallet before and after. `pay`: what
    end_without_host gave; None: it has failed there already."""
    if pay is None:
        return
    # SOLO-SWITCHES.md 10, items 2 and 3: each member's own wallet, through its program's own count (wallet-coins):
    # nothing before E, and once the distribution is buried exactly its share, one coin
    paid = {who: pay[r.order.index(r.script[who])] for who in MEMBERS}
    walks_ended(r, paid)
    r.ok(all(t == (0, 0) for t in r.before.values()), "before the end date each member's own wallet held nothing")
    end = time.time() + 240
    while time.time() < end and not all(wallet_total(m) == (1, paid[who]) for who, m in r.ms.items()):
        if not r.to(r.clock.net.tip() + 1):
            return
        time.sleep(1)
    for who, m in r.ms.items():
        r.ok(wallet_total(m) == (1, paid[who]),
             "%s's own wallet now holds one coin of exactly its share, %d sat (it says %s)" % (who, paid[who], wallet_total(m)))


def tree_hash(folder, but=()):
    """Every file of `folder` but the names in `but`, by its bytes."""
    out = {}
    for root, _, files in os.walk(folder):
        for f in files:
            path = os.path.join(root, f)
            rel = os.path.relpath(path, folder)
            if rel not in but:
                with open(path, "rb") as fh:
                    out[rel] = hashlib.sha256(fh.read()).hexdigest()
    return out


# What a start over the libraries of the programs people install says of a folder that holds a solo factory, today:
# the member's funding engine calls its records damage, the host's another version's. SOLO-SWITCHES.md 9, row h
# (step 5, row 22) gives both one name, builder-version-newer, and writes nothing at all: that change owns this line.
START_REFUSED = {"member": r"fatal why=start-storage-corrupt", "host": r"fatal why=start-version-mismatch"}
ACTED = (r"chan-resumed|chan-ready|slot-opened|broadcast-queued|package-queued|test-broadcast-raw|sign-begin|sign-refused|"
         r"fund-report|exit-attempt|exit_ended|payout-index")


def release_refuses(r, libs, release):
    """Outcome 5 of the switch (SOLO-SWITCHES.md 7, step 7): the wallet folders this run made, each holding a solo
    factory, as they were while it was Live (copied with every program down) and as they are at its end, copied and
    given to (a) the program people install, which refuses a folder of the local test chain
    whole and changes nothing in it but its lock file; (b) the test program over the libraries people install, on
    the folder's own chain: its start is refused by name every time it tries, nothing of the factory is loaded,
    shown, signed or sent, and the journal gets no record: only its count of starts."""
    for _, p in r.all():
        if p.p.poll() is None:
            p.p.kill()
        p.exit_code(timeout=10)
    for who, role, when in (("host", "host", "live"), ("m1", "member", "live"), ("host", "host", "ended"),
                            ("m1", "member", "ended")):
        src = os.path.join(r.w.work, ("live-" if when == "live" else "") + who)
        if not r.ok(os.path.isdir(src), "%s's folder, %s, is there to be given to a release" % (who, when)):
            continue
        conn = ["--listen", "127.0.0.1:%d" % r.w.port] if role == "host" else \
            ["--connect", "%s@127.0.0.1:%d" % (r.w.hkey, r.w.port)]
        if release:
            copy = os.path.join(r.w.work, "copy-release-%s-%s" % (when, who))
            shutil.rmtree(copy, ignore_errors=True)
            copy_folder(src, copy)
            was = tree_hash(copy, ("lock",))
            # a test network by name, never the program's default: the folder's own (the local test chain) is one the
            # program people install does not have, so what refuses here is the folder's network, before any lock
            q = subprocess.run([release, "--data-dir", copy, "--role", role, "--name", who, "--network", "testnet4",
                                "--no-chain", "--no-interface"] + conn,
                               stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=120)
            said = q.stdout + q.stderr
            r.ok(q.returncode not in (0, None) and "belongs to a %s regtest; refusing to start" % role in said
                 and tree_hash(copy, ("lock",)) == was,
                 "the program people install refuses %s's folder (%s) as the local test chain's (exit %d) and changes no "
                 "file of it" % (who, when, q.returncode))
        if libs:
            copy = os.path.join(r.w.work, "copy-libs-%s-%s" % (when, who))
            shutil.rmtree(copy, ignore_errors=True)
            copy_folder(src, copy)
            was = dump_journal(copy, r.w.exe)
            a = unlock_args([libs, "--data-dir", copy, "--role", role, "--name", who, "--test-regtest", "--no-chain",
                             "--no-interface", "--test-engines", "0", "--test-commands"] + conn)
            try:
                q = subprocess.run(a, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=120)
                out, code = q.stdout + q.stderr, q.returncode
            except subprocess.TimeoutExpired as e:
                out, code = (e.stdout or b"").decode(errors="replace") + (e.stderr or b"").decode(errors="replace"), None
            r.ok(code not in (0, None) and re.search(START_REFUSED[role], out) is not None,
                 "the libraries people install refuse to start on %s's folder (%s), by name (exit %s)" % (who, when, code))
            r.ok(re.search(ACTED, out) is None,
                 "and load, show, sign and send nothing of its factory%s" % (
                     "" if re.search(ACTED, out) is None else " (%s)" % re.search(ACTED, out).group(0)))
            now = dump_journal(copy, r.w.exe)
            r.ok(now[:len(was)] == was and all(e[0] == "INCN" for e in now[len(was):]),
                 "its journal holds every record as it was and no new one: only the %d starts are counted" % (len(now) - len(was)))


def no_idle_lock(r):
    """No member's wallet can lock itself in this run, which can be longer than the 900 s after which one nobody touches does
    (local-api.md 4.10): each member's own API, asked now, says never, as it was told at its first start (Run.stays_open); and
    no program, the host's too, has locked itself. The host is told nothing: the factory it hosts holds its lock."""
    for n in MEMBERS:
        after = PW.lock_after(r.w.ports[n])
        r.ok(after is None, "%s's wallet stays open until its program ends (%s)" % (n, after))
    for who, p in r.all():
        r.ok(not has(p, r"idle-lock dropped"), "%s's wallet has not locked itself" % who)


def at_node(r):
    """The funding transaction as the node has it, its id then in r.funding; None, said as a failed check, when it does not
    come. The host queues it when the round ends and sends it a moment later."""
    tx, end = chain_tx(r.rt, r.funding), time.time() + 60
    while not tx and time.time() < end and r.refusal() is None:
        time.sleep(0.2)
        tx = chain_tx(r.rt, r.funding)
    if not r.ok(bool(tx), "the node has the funding the host sent (refused: %s)" % (r.refusal(),)):
        return None
    r.funding = tx.get("txid", r.funding)
    return tx


def copy_folder(src, to):
    """A wallet folder of a program that is down, copied whole but for a socket it left behind (*.sock), which is no file."""
    shutil.copytree(src, to, ignore=shutil.ignore_patterns("*.sock"))


def case(exe, work, rt, name, folder, host_stays, libs=None, release=None):
    r = Run(exe, work, rt, name, folder)
    try:
        r.stop = None
        r.funding = form(r)
        if r.funding is None:
            stopped(r)
            return
        tx = at_node(r)
        if not tx:
            return
        funded(r, tx)
        if not r.ok(bury(rt, [p for _, p in r.all()], r.t), "it is buried, and every party is Live by its own chain view"):
            return
        if not restart_all(r):
            return
        no_idle_lock(r)
        if not host_stays:
            r.h.p.kill()
            r.h.exit_code(timeout=10)
            if not r.to(r.E - 1):
                return
            r.ok(not r.spender(r.funding, 0).get("spent"), "nothing spends the funding before the end date")
            r.before = {who: wallet_total(m) for who, m in r.ms.items()}
        if not r.to(r.E + 12):
            return
        if host_stays:
            end_with_host(r)
        else:
            wallets_without_host(r, end_without_host(r))
        r.ok(len(r.alive()) == (4 if host_stays else 3), "every process still runs")
        no_idle_lock(r)
        r.w.clean(name)
        release_refuses(r, libs, release)
    finally:
        r.w.stop()
        kill_all(r.w.procs)


def main():
    a, libs, release = sys.argv[1:], None, None
    for opt in ("--release-libs", "--release"):   # the two programs over the libraries people install (outcome 5)
        if opt in a:
            i = a.index(opt)
            libs, release = (a[i + 1], release) if opt == "--release-libs" else (libs, a[i + 1])
            del a[i:i + 2]
    cases = [c for c in (("1 the host stays", "stays", True), ("2 the host stops", "gone", False)) if "--ending=" + c[1] in a]
    a = [x for x in a if x not in ("--ending=stays", "--ending=gone")]
    if len(cases) != 1 or not 2 <= len(a) <= 3 or any(x.startswith("--") for x in a):
        print("usage: GAZPACHO_TEST_SOLO WORK_DIR [BITCOIN_BIN_DIR], and one of --ending=stays, --ending=gone")
        return 2
    exe, work, bindir = a[0], a[1], a[2] if len(a) > 2 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    for name, folder, host_stays in cases:
        sub = os.path.join(work, folder)
        os.makedirs(sub, exist_ok=True)
        rt = Regtest(bindir, sub)
        try:
            case(exe, sub, rt, name, folder, host_stays, libs, release)
        finally:
            rt.stop()
    return check.result("program_solo_factory_%s_regtest" % cases[0][1], work)


if __name__ == "__main__":
    sys.exit(main())
