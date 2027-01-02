#!/usr/bin/env python3
"""program_solo_payments_regtest: the stage 1 run, payments over a real solo factory, from the first balance to the
last satoshi on the chain (docs/design-2026-12/SOLO-PAYMENT-RUN.md, which says what no step here can see). Built on
tentative owner decisions (2026-12-07).

    python3 -I solo_payments_regtest.py GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR [--ending=stays | --ending=gone]
                                        [--until-the-switch | --until-payments]

It goes on from solo_factory_regtest.py: its lobby, its factory (a host and three members, four programs with their own
signers, channels of 1,000,000 sat, every balance 0), buried, Live, killed and restarted. Nothing here opens a channel,
fakes a hold or passes a gate: no --test-pay-live, asserted of every process. Exits 77 (skipped) without bitcoind. Test
builds only.

Both runs:
  - the host pays the members' invoices: 200 (dust), 6,000, 4,800 and 4,000 sat;
  - m1 to m2, m2 to m3, m3 to m1, 2,300 sat and more, and one of 21 sat;
  - the payer killed after its add, the host with the payment taken and not yet offered on, the payee after its
    fulfil, each once in the middle of a payment; then all four, and one more payment;
  - refused, nothing moved: one satoshi over a balance, one over the cap (at the payee, at the host that pays, at the
    host that forwards), an invoice paid already; then m1 filled exactly to the cap, and one satoshi more refused.
  1 (stays) the host stays. m1, at the cap, first pays another member once. Every pair of payer and payee pays once at the
    last height its dates allow and is refused at the next (run_dates.py). The host gave notice, and publishes each
    member's latest state before the end date E: each member gets exactly its balance.
  2 (gone) the host is gone after the last payment. m2's wallet is locked before E. Each of the three, the locked one
    too, sends the distribution by itself; each member gets a third of the funding, its whole channel and more.
THE MEMBERS' WALLETS STAY OPEN FOR THE WHOLE RUN. Nobody uses them, and a wallet left alone for 15 minutes locks itself; a
locked member cannot be paid until somebody unlocks it. So each is told once, at its first start and by its own API, never
to lock itself; only test networks take that. A member found locked all the same fails the run by name. For the signet run,
which lasts days, this means that the members' keys are in the memory of running programs from the first day to the last:
test coins and words made for that run alone, and the setting put back (900) or the wallets deleted after it.
At the end of both, each member's OWN wallet, after a restart: its API shows the amount and the coin, its words give the
coin's script, and Bitcoin Core spends the coin from those words alone (pay_wallet.py).

Two ledgers. pay_ledger.Book is kept from the payments alone, with the fee of the terms this test wrote, and compared
after every step with both ends of every channel, both commitments of each, output by output, every journal, and every
payment on record. Whose each key is, each script and each signature, is asked of the words this test gave the programs
(pay_wallet.Words), never of a program's first answer. tools/chain-ledger.py counts the end from the chain alone: every output in a named group with its
total from the Book, every anchor, every fee. What each program says it sent is compared with what it should have sent.

TODAY (--until-the-switch, as the two ctests run it): no build forms the factory. The test passes only when it stops at
the host's refusal to fund it, by name, as solo_factory_regtest.py has it. EVERYTHING AFTER THAT HAS NEVER RUN on a real
factory. The payment steps have run over the stand-in (solo_payments_rehearsal.py), the ledger against planted errors
(pay_ledger_test.py), the dates as arithmetic (run_dates.py), the wallet's questions on a node (pay_wallet_regtest.py).
The change that opens the switch puts --until-payments in place of the option: then the factory must live at zero, every
channel have its terms and its channel_ready at both ends, and the first invoice be refused, not_live. The change that
turns payments on takes that out.
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import d2_ready_regtest as D  # noqa: E402
import pay_ledger as L  # noqa: E402
import pay_steps as P  # noqa: E402
import pay_wallet as PW  # noqa: E402
import payments_harness as H  # noqa: E402
import run_dates as RD  # noqa: E402
import solo_factory_regtest as S  # noqa: E402
from gzp_harness import kill_all  # noqa: E402
from lobby import parse_tlv, started  # noqa: E402
from slice1 import Regtest, bury, chain_tx  # noqa: E402

check = S.check
TERM_FEE_BASE, TERM_FEE_PPM = 66, 68              # terms.md 4.6, in the current values
LAST_SAT = {"m1": 300, "m2": 100, "m3": 100, "host": 100}     # what each pays at its last height: m1, at the cap, pays first
WIND_DOWN = 36                                    # lobby.T1's, as written there
UNTIL_PAYMENTS = False


class Run(S.Run):
    """solo_factory_regtest's run, its members with a key store (a locked wallet needs one) and options at a restart, and
    told at their first start never to lock themselves."""

    def __init__(self, *a):
        super().__init__(*a)
        self.never = set()

    def start_host(self, *extra):
        self.h = self.clock.add(self.w.host("--test-host-recovery", *S.TICK, *self.clock.args(), *extra))
        return self.h

    def start_member(self, n, *extra):
        store = os.path.join(self.w.work, "keystore-" + n)
        os.makedirs(store, exist_ok=True)
        words = () if D.WORDS[n][0] else PW.entropy(n)      # D.member gives m1 and m2 theirs; here every member has some
        self.ms[n] = self.clock.add(D.member(self.w, n, S.TICK + tuple(self.clock.args()) + ("--test-key-store", store) + words + extra))
        if n not in self.never:
            self.never.add(n)
            ok, said = PW.no_idle_lock(self.w.ports[n])
            check(ok, "%s's wallet is told by its own API never to lock itself, and saves it (%s)" % (n, said))
        return self.ms[n]


class Factory(P.Steps):
    """The run's own programs as payments_harness.py's Factory: nothing opened, nothing started here."""

    def __init__(self, r):
        self.r, self.exe, self.work, self.check, self.rt = r, r.w.exe, r.w.work, check, None
        self.host = H.Party("host", "host")
        self.host.proc, self.hkey, self.fail_codes = r.h, r.w.hkey, {}
        self.members = {}
        for n in S.MEMBERS:
            self.members[n] = m = H.Party(n, "member")
            m.proc = r.ms[n]
            m.chan = m.proc.find(r"chan-resumed channel=(\w+)")[1].group(1)
        fees = dict(parse_tlv(r.t.current))
        book = L.Book(S.MEMBERS, S.CAPACITY, *(int.from_bytes(fees[k], "big") for k in (TERM_FEE_BASE, TERM_FEE_PPM)), PW.Words())
        self.set_up(book)
        self.hosts = [p for p in r.w.procs if p.name.startswith("host-")]
        book.scripts = {n: r.script[n].hex() for n in S.MEMBERS}

    def start(self, party, extra=()):
        party.proc = self.r.start_host(*extra) if party is self.host else self.r.start_member(party.name, *extra)
        if "--test-stay-locked" not in extra:
            self.check(started(party.proc), "%s starts" % party.proc.name)
        return party.proc

    def forget(self, proc):
        if proc in self.r.clock.procs:
            self.r.clock.procs.remove(proc)

    def block(self):
        self.r.to(self.r.clock.net.tip() + 1)

    def places(self):
        """Each channel's output from its commitment 0, and each member's depth: two of the three share a transaction."""
        self.identify()
        at = [x[0] for x in self.book.funding.values()]
        self.depth = {n: at.count(x[0]) for n, x in self.book.funding.items()}      # alone on the root 1, two below it 2
        self.check(sorted(self.depth.values()) == [1, 2, 2] and len(set(self.book.funding.values())) == 3,
                   "three channels, three outputs, two of them of one transaction (%s)" % self.book.funding)

    def runs(self, name):
        """Every program `name` has had, in order."""
        return [p for p in self.r.w.procs if p.name.rsplit("-", 1)[0] == name]

    def sent(self, name):
        """Every transaction `name`'s programs said they broadcast, packages too."""
        out = []
        for p in self.runs(name):
            with p.cv:
                lines = list(p.lines)
            out += L.broadcasts(lines)
        return out

    def ready(self):
        """Each channel has its terms and its channel_ready at both ends: what refuses a payment is none of these."""
        for n, m in self.members.items():
            for who in (n, "host"):
                said = [any(p.count(line % m.chan) for p in self.runs(who)) for line in (r"chan-terms channel=%s ", r"chan-ready channel=%s\b")]
                self.check(all(said), "%s's channel has its terms and its channel_ready at %s (%s)" % (n, who, said))


def stay_open(r):
    """Each member, killed and started again, still never locks itself. Nobody uses these wallets for the hours the blocks
    take; one that locked itself could not be paid, would answer nothing, and the run would end there."""
    for n in S.MEMBERS:
        after = PW.lock_after(r.w.ports[n])
        check(after is None, "%s's wallet, started again, still stays open until its program ends (%s)" % (n, after))


def end_date(r, f):
    """In both runs, before anything is paid: E is the host's word, so every other party is asked for its own. Each saved
    it in its proposal, and each running program counts a channel to it by that channel's terms: a member that is
    early sends what the node refuses until E, so at E itself nothing tells it from one that is right."""
    odd = {who: e for who, e in r.ends.items() if e != r.E}
    check(set(r.ends) == {"host", *f.members} and not odd, "every party saved the same end date, %d (%s)" % (r.E, odd or sorted(r.ends)))
    for n, m in f.members.items():
        line = r"chan-terms channel=%s .*\bend=(\d+)\b" % m.chan
        for who, p in ((n, m.proc), ("the host", f.host.proc)):
            p.wait_for(line, timeout=30)
            got = sorted({int(x.group(1)) for _, x in S.lines(p, line)})
            check(got == [r.E], "%s counts %s's channel to the end date %d (%s)" % (who, n, r.E, got))
    low, high = RD.end_bounds(r.formed_at, S.LIFE + WIND_DOWN, max(RD.DEPTH.values()))
    check(low <= r.E <= high, "the end date every party saved, %d, is within what the terms give: %d to %d" % (r.E, low, high))


def the_dates(r, f):
    """Each payer and payee once at the last height its dates allow, once refused at the next; all before the host may
    start. The first height at which the host may start, or None when the run cannot go on."""
    first = r.E
    for n, m in f.members.items():
        d, force_by = f.depth[n], RD.force_by(r.E, f.depth[n])
        for who, p, want in ((n, m.proc, RD.own_stop(r.E, d)), ("the host", f.host.proc, RD.host_stop(r.E, d))):
            got = p.find(r"chan-terms channel=%s .* end=%d .* stop=(\d+) force_by=%d$" % (m.chan, r.E, force_by))[1]
            check(got is not None and int(got.group(1)) == want, "%s's stop date for %s is %d (%s)"
                  % (who, n, want, got.group(1) if got else None))
        said, end, notes = r"rec-notice .*from=(\d+) by=(\d+) why=end_of_life", time.time() + 30, []
        while not notes and time.time() < end:
            notes = [x for p in f.runs(n) for _, x in S.lines(p, said)]
            time.sleep(0 if notes else 0.5)
        if check(notes, "%s has the host's notice" % n):
            start, by = (int(x) for x in notes[-1].groups())
            check(by == force_by, "%s: the last start it names is %d (%s)" % (n, force_by, by))
            first = min(first, start)
    if not f.make_room():
        return None
    plan = RD.steps(r.E, f.depth)
    bad = RD.problems(plan, r.E, f.depth, first) + RD.recovery_problems(r.E, f.depth, first)
    if not check(not bad and r.clock.net.tip() < plan[0][0], "every last payment comes before E - %d, the first start the notices name, and "
                 "is still ahead at E - %d (%s)" % (r.E - first, r.E - r.clock.net.tip(), bad)):
        return None
    invs = {n: f.invoice(n, 100, expires=P.WEEK) for n in f.members}
    if not all(invs.values()):
        return None
    for n, inv in invs.items():
        c = int.from_bytes(inv[73:77], "big")
        check(c == RD.invoice_c(f.depth[n]), "%s's invoice asks for %d blocks (%d)" % (n, RD.invoice_c(f.depth[n]), c))

    def refused(payer, payee, when):
        if payer == "host":
            f.host_refuse(payee, invs[payee], RD.AFTER, "%s the host pays %s" % (when, payee))
        else:
            f.refuse(payer, invs[payee], 100, RD.AFTER, "%s %s pays %s" % (when, payer, payee))

    for height, payer, payee, what in plan:
        if not r.to(height):
            return None
        at, sat = "at E - %d" % (r.E - height), LAST_SAT[payer]
        if what == RD.AFTER:
            refused(payer, payee, at)
        elif not check((f.host_pay(payee, sat, block=False) is not None) if payer == "host" else f.pay(payer, payee, sat, block=False),
                       "%s %s still pays %s" % (at, payer, payee)):
            return None
        check(r.clock.net.tip() == height, "no block came between")
    if not r.to(first - 1):
        return None
    for payer, payee in sorted({(a, b) for _, a, b, _ in plan}):
        refused(payer, payee, "still at E - %d, the last block before the host may start," % (r.E - first + 1))
    return first


def wallets(r, f, paid):
    """Each member's OWN wallet, all started again. paid: {member: (txid, vout, sat, script)}, the coin the end gave it.
    The API's answer is a named check of its own, as branch member-wallet-shown writes it (spec/local-api.md 18): state
    complete, the coin, its amount free, the status the same. Before that branch a member's GET /wallet is 0 and empty
    whatever it owns, and THIS RUN FAILS HERE. An address asked of a member is refused by name, there too."""
    for n in f.members:
        if n not in f.gone and f.up(n):
            f.stop(f.members[n])
        f.start(f.members[n])
    for n, (txid, vout, sat, script) in sorted(paid.items()):
        p = f.members[n].proc
        check(p.wait_for(r"member-payout-wallet opened", timeout=30) is not None and not p.count(r"payout-index-take"),
              "%s, started again, opens its payout wallet and takes no new index" % n)
        check(p.wait_for(r"wallet-coins count=1 total_sat=%d\b" % sat, timeout=60) is not None, "%s's wallet finds the coin, %d sat, by its own scan" % (n, sat))
        check(script in PW.scripts(n), "%s's %d sat are at a script its own words give" % (n, sat))
        got = PW.Api(r.w.ports[n]).address()
        check(got == (501, "not_in_this_release"), "%s's POST /wallet/address is refused by name: a host's alone (%s)" % (n, got))
        ok, said = PW.shows(r.w.ports[n], {(txid, vout): sat}, member=True)
        check(ok, "MEMBER-WALLET-API %s's own wallet, started again, shows %d sat and that coin alone (%s)" % (n, sat, said))
        ok, why = PW.spend(r.rt, n, (txid, vout), "end")
        check(ok, "%s's words alone spend the coin, mined and confirmed (%s)" % (n, why))


def paid_by(r, txid, script):
    """(txid, vout, sat, script) of the one output of `txid` to this script; 0 sat when there is none."""
    if not txid:
        return None, None, 0, script
    t = L.CL.parse_tx(bytes.fromhex(r.rt.esplora("/tx/%s/hex" % txid)))
    got = [(txid, i, o["value"], script) for i, o in enumerate(t["outputs"]) if o["script"] == script]
    return got[0] if len(got) == 1 else (txid, None, 0, script)


def run_1_end(r, f):
    """Every last payment, then the host publishes each member's latest state before E."""
    book, first = f.book, the_dates(r, f)
    if first is None:
        return
    check(not r.spender(r.funding, 0).get("spent"), "nothing spends the funding before the height the notices name")
    last, mine = {n: f.raw(n) for n in f.members}, f.view().own
    if not r.to(r.E + 12):
        return
    f.everyone("after the end date")
    commit = {n: L.CL.parse_tx(bytes.fromhex(x))["txid"] for n, x in last.items()}
    on = {}
    for n in f.members:
        s = r.spender(*book.funding[n])
        on[n] = s.get("txid")
        check(s.get("spent") and s["txid"] == commit[n], "%s's channel ends with the host's latest commitment, no older one" % n)
        check(s.get("spent") and s["status"]["block_height"] <= r.E - (RD.B - 1), "%s: confirmed in time to be buried by E" % n)
    tree = {r.spender(r.funding, 0).get("txid"), *(x[0] for x in book.funding.values())}
    check(len(tree) == S.TREE_TXS, "the tree is %d transactions" % S.TREE_TXS)
    for n in f.members:
        at, vout = book.funding[n]
        if check(at in tree and r.spender(r.funding, 0).get("spent"), "%s's channel output is on the chain" % n):
            o = L.CL.parse_tx(bytes.fromhex(r.rt.esplora("/tx/%s/hex" % at)))["outputs"][vout]
            check(o["script"] == book.words.script.get(n) and o["value"] == S.CAPACITY,
                  "and it is %s's by the words: the key of the host's factory key and its own, %d sat" % (n, S.CAPACITY))
            check(mine[n][0].signed_for(o["script"], o["value"]), "%s's own latest commitment was signed for that output: it could have left alone" % n)
    bad = L.sent_problems(f.sent("host"), [r.funding, *sorted(x for x in tree if x), *commit.values()])
    check(not bad, "the host sent the funding, the tree and the latest commitments, and nothing else but their anchors' children (%s)" % bad)
    for n in f.members:
        bad = L.sent_problems(f.sent(n), [], [x for x in tree if x])
        check(not bad, "%s sent at most tree steps and their anchors' children: no commitment, no payout (%s)" % (n, bad))
    check(sum(v for _, v in book.chain_forced(last, S.TREE_TXS, S.TREE_TX_FEE)[1]) == S.FUNDING_SAT, "the ledger's own groups add up to the funding")
    ok, err = book.chain_end(lambda groups, expect: S.ledger(r, "payments", groups, expect), r.funding, last, S.TREE_TXS, S.TREE_TX_FEE)
    check(ok, "every satoshi of %d: %s to the members, the rest the host's, the anchors and the fees %s" % (S.FUNDING_SAT, book.bal, err))
    paid = {n: paid_by(r, on[n], book.scripts[n]) for n in f.members}
    for n in f.members:
        check(paid[n][2] == book.bal[n], "%s got exactly its balance, %d (%d)" % (n, book.bal[n], paid[n][2]))
    wallets(r, f, paid)


def run_2_end(r, f):
    """The host gone, m2 locked: each member's own wallet sends the distribution at E."""
    owed = dict(f.book.bal)
    f.kill(f.host)
    f.gone.add("host")
    f.check_money("the host is gone")
    bad = L.sent_problems(f.sent("host"), [r.funding])
    check(not bad, "before it went the host sent the funding and nothing else: no tree step, no commitment (%s)" % bad)
    inv = f.invoice("m2", 100, refused="host_offline", timeout=5)
    check(inv is None, "with no host no invoice is made")
    if not r.to(r.E - 20):
        return
    check(f.stop(f.members["m2"]) == 0, "m2 stops")
    lock = f.start(f.members["m2"], ("--test-stay-locked",))
    check(lock.wait_for(r"lwatch state=watcher_locked ", timeout=60) is not None and
          lock.wait_for(r"lwatch-bundle-entry index=0 .*end_height=%d .*solo=1" % r.E, timeout=60) is not None,
          "m2 is locked, and its watcher holds the factory's end")
    if not r.to(r.E - 1):
        return
    check(not r.spender(r.funding, 0).get("spent"), "nothing spends the funding before the end date")
    if not r.to(r.E):
        return
    # At the tip E the distribution can be sent and is in no block yet: whoever sends it does so by itself.
    end, sent = time.time() + 60, {}
    while time.time() < end and len(sent) < 3:
        tx = r.spender(r.funding, 0).get("txid")
        sent = {n for n in f.members if tx and tx in {t["txid"] for t in f.sent(n)}}
        time.sleep(0.5)
    check(sent == set(f.members), "each member's own program sends the distribution, the locked one too (%s)" % sorted(sent))
    if not r.to(r.E + 12):
        return
    f.everyone("after the end date")
    S.end_without_host(r)
    share = (S.FUNDING_SAT - S.ANCHOR_SAT - S.DISTRIBUTION_FEE) // 3
    check(all(share >= b for b in owed.values()), "each member's share, %d or more, covers what it was owed, %s; the rest, %d, "
          "is what the host lost by staying away" % (share, owed, S.FUNDING_SAT - S.ANCHOR_SAT - S.DISTRIBUTION_FEE - sum(owed.values())))
    tx = r.spender(r.funding, 0).get("txid")
    for n in f.members:
        bad = L.sent_problems(f.sent(n), [tx])
        check(not bad, "%s sent the distribution and nothing else but its anchor's child (%s)" % (n, bad))
    if tx:
        wallets(r, f, {n: paid_by(r, tx, f.book.scripts[n]) for n in f.members})
    f.everyone("m2 unlocked again")


def at_node(r):
    """The funding as the node has it, waited for: the host queues it, and sends it a moment later. {} when something
    refuses first, or after a minute."""
    tx, end = chain_tx(r.rt, r.funding), time.time() + 60
    while not tx and time.time() < end and r.refusal() is None:
        time.sleep(0.2)
        tx = chain_tx(r.rt, r.funding)
    return tx


def case(exe, work, rt, name, folder, host_stays):
    r = Run(exe, work, rt, name, folder)
    try:
        r.stop, r.formed_at = None, rt.cli("getblockcount") + 1      # the block that pays the host its coin; no other until the funding
        r.funding = S.form(r)
        if r.funding is None:
            S.stopped(r)
            return
        if not r.ok(not S.UNTIL, "the switch is open: put --until-payments for --until-the-switch in program/CMakeLists.txt"):
            return
        tx = at_node(r)
        if not r.ok(tx, "the node has the funding the host sent (refused: %s)" % (r.refusal(),)):
            return
        r.funding = tx.get("txid", r.funding)
        S.funded(r, tx)
        if not r.ok(bury(rt, [p for _, p in r.all()], r.t), "it is buried, and every party is Live by its own chain view"):
            return
        if not S.restart_all(r):
            return
        stay_open(r)
        f = Factory(r)
        end_date(r, f)
        ok, said = PW.shows(r.w.ports["host"], {(r.funding, 1): r.change[1]})
        r.ok(ok, "the host's own wallet holds the change, %d, and no other coin (%s)" % (r.change[1], said))
        f.places()
        f.check_money("%s: every balance 0" % name)
        if UNTIL_PAYMENTS:
            f.ready()
            f.invoice("m1", 6000, refused="not_live")
            f.check_money("payments are shut")
        else:
            live = f.first_balances() and f.payments()
            if live:
                f.refusals()
            if r.ok(live, "every payment was made"):
                (run_1_end if host_stays else run_2_end)(r, f)
        r.w.clean(name)
    finally:
        r.ok(r.w.procs and not any("--test-pay-live" in p.p.args for p in r.w.procs), "no program was ever given --test-pay-live")
        r.w.stop()
        kill_all(r.w.procs)


def main():
    global UNTIL_PAYMENTS
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    words = [x for x in sys.argv[1:] if x.startswith("--")]
    S.UNTIL, UNTIL_PAYMENTS = "--until-the-switch" in words, "--until-payments" in words
    runs = [x for x in (("1 the host stays", "stays", True), ("2 the host is gone", "gone", False)) if "--ending=" + x[1] in words]
    known = {"--until-the-switch", "--until-payments", "--ending=stays", "--ending=gone"}
    if set(words) - known or len(words) != len(set(words)) or len(a) not in (2, 3) or len(runs) != 1 or S.UNTIL and UNTIL_PAYMENTS:
        print("usage: GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR], one --ending=stays or --ending=gone, at most one of --until-the-switch, --until-payments")
        print("the members' wallets stay open (no idle lock) for the whole run: see the head of this file")
        return 2
    exe, work, bindir = os.path.abspath(a[0]), os.path.abspath(a[1]), a[2] if len(a) > 2 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    for name, folder, host_stays in runs:
        os.makedirs(work, exist_ok=True)
        rt = Regtest(bindir, work)
        try:
            case(exe, work, rt, name, folder, host_stays)
        finally:
            rt.stop()
    return check.result("program_solo_payments_%s_regtest" % runs[0][1], work)


if __name__ == "__main__":
    sys.exit(main())
