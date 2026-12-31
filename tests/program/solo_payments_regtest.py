#!/usr/bin/env python3
"""program_solo_payments_regtest: the stage 1 run, payments over a real solo factory, from the first balance to the
last satoshi on the chain (docs/design-2026-12/SOLO-PAYMENT-RUN.md, which says what no step here can see). Built on
tentative owner decisions (2026-12-07).

    python3 -I solo_payments_regtest.py GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR [--until-the-switch | --until-payments]

It goes on from solo_factory_regtest.py: its lobby, its factory (a host and three members, four programs with their own
signers, channels of 1,000,000 sat, every balance 0), buried, Live, killed and restarted. Nothing here opens a channel,
fakes a hold or passes a gate: no --test-pay-live. Exits 77 (skipped) without bitcoind. Test builds only.

Both runs:
  - the host pays the members' invoices: 6,000, 5,000 and 4,000 sat;
  - m1 to m2, m2 to m3, m3 to m1, 2,300 sat and more, and one of 21 sat;
  - the payer killed after its add, the host with the payment taken and not yet offered on, the payee after its
    fulfil, each once in the middle of a payment; then all four, and one more payment;
  - refused, nothing moved: one satoshi over a balance, one over the cap (at the payee, at the host that pays, at the
    host that forwards), an invoice paid already.
  1 the host stays. After the stop date every payment is refused. The host gives notice, then publishes each
    member's latest state before the end date E: each member gets exactly its balance.
  2 the host is gone after the last payment. m2's wallet is locked before E. Each of the three, the locked one too,
    sends the distribution by itself; each member gets a third of the funding, its whole channel and more.

Two ledgers. pay_ledger.Book is kept from the payments alone, with the fee of the terms this test wrote, and compared
after every step with both ends of every channel, both commitments by txid, the host's signed commitment output by
output, every journal, and every payment on record. tools/chain-ledger.py counts the end from the chain alone: every
output in a named group with its total from the Book, every anchor, every fee. After every step every program that
should run must run.

TODAY (--until-the-switch, as the ctest runs it): no build forms the factory. The test passes only when it stops at the
host's refusal to fund it, by name, as solo_factory_regtest.py has it. EVERYTHING AFTER THAT HAS NEVER RUN on a real
factory. The payment steps have run over the stand-in (solo_payments_rehearsal.py), the ledger against planted errors
(pay_ledger_test.py). The change that opens the switch puts --until-payments in place of the option: then the
factory must live at zero and the first invoice be refused, not_live. The change that turns payments on takes that out.
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import d2_ready_regtest as D  # noqa: E402
import pay_ledger as L  # noqa: E402
import pay_steps as P  # noqa: E402
import payments_harness as H  # noqa: E402
import solo_factory_regtest as S  # noqa: E402
from gzp_harness import kill_all  # noqa: E402
from lobby import parse_tlv, started  # noqa: E402
from slice1 import Regtest, bury, chain_tx  # noqa: E402

check = S.check
TERM_FEE_BASE, TERM_FEE_PPM = 66, 68              # terms.md 4.6, in the current values
A, B, M, M_HOST, PAY_STOP = 6, 3, 14, 8, 6        # exit.md 4.3, signet's
UNTIL_PAYMENTS = False


class Run(S.Run):
    """solo_factory_regtest's run, its members with a key store (a locked wallet needs one) and options at a restart."""

    def start_host(self, *extra):
        self.h = self.clock.add(self.w.host("--test-host-recovery", *S.TICK, *self.clock.args(), *extra))
        return self.h

    def start_member(self, n, *extra):
        store = os.path.join(self.w.work, "keystore-" + n)
        os.makedirs(store, exist_ok=True)
        self.ms[n] = self.clock.add(D.member(self.w, n, S.TICK + tuple(self.clock.args()) + ("--test-key-store", store) + extra))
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
        book = L.Book(S.MEMBERS, S.CAPACITY, *(int.from_bytes(fees[k], "big") for k in (TERM_FEE_BASE, TERM_FEE_PPM)))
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
        for n in self.members:
            t = L.CL.parse_tx(bytes.fromhex(self.raw(n)))
            self.book.funding[n] = (t["inputs"][0]["prev_txid"], t["inputs"][0]["prev_vout"])
        at = [x[0] for x in self.book.funding.values()]
        self.depth = {n: at.count(x[0]) for n, x in self.book.funding.items()}      # alone on the root 1, two below it 2
        self.check(sorted(self.depth.values()) == [1, 2, 2] and len(set(self.book.funding.values())) == 3,
                   "three channels, three outputs, two of them of one transaction (%s)" % self.book.funding)

    def force_by(self, n):
        """exit.md 4.4a: the last height the host may start at for n: the tree steps, then the commitment."""
        return self.r.E - (B - 1) - (self.depth[n] + 1) * A - M_HOST

    def sent(self, name):
        """The txids of every transaction `name`'s programs said they broadcast."""
        out = set()
        for p in self.r.w.procs:
            if p.name.rsplit("-", 1)[0] == name:
                out |= {L.CL.parse_tx(bytes.fromhex(m.group(1)))["txid"] for _, m in S.lines(p, r"test-broadcast-raw len=\d+ hex=(\w+)")}
        return out


def after_the_stop_date(r, f):
    """Every invoice made before it, every payment tried at the last member's stop date: refused, nothing moved."""
    stop = {n: f.force_by(n) - PAY_STOP - (M - M_HOST) for n in f.members}      # a member counts M where the host counts M_host
    for n, m in f.members.items():
        for who, p, want in ((n, m.proc, stop[n]), ("the host", f.host.proc, f.force_by(n) - PAY_STOP)):
            got = p.find(r"chan-terms channel=%s .* end=%d .* stop=(\d+) force_by=%d$" % (m.chan, r.E, f.force_by(n)))[1]
            check(got is not None and int(got.group(1)) == want, "%s's stop date for %s is %d (%s)"
                  % (who, n, want, got.group(1) if got else None))
    invs = {n: f.invoice(n, 100, expires=P.WEEK) for n in f.members}
    if not all(invs.values()) or not r.to(max(f.force_by(n) - PAY_STOP for n in f.members)):
        return False
    for payer, payee in (("m1", "m2"), ("m2", "m3"), ("m3", "m1")):
        f.refuse(payer, invs[payee], 100, "too_close_to_end", "after the stop date: %s pays %s" % (payer, payee))
        f.host_refuse(payee, invs[payee], "too_close_to_end", "after the stop date: the host pays %s" % payee)
    return True


def run_1_end(r, f):
    """The host gives notice, waits, and publishes each member's latest state before E."""
    book, first = f.book, None
    for n in f.members:
        note = f.members[n].proc.wait_for(r"rec-notice .*from=(\d+) by=(\d+) why=end_of_life", timeout=30)
        if check(note is not None, "%s has the host's notice" % n):
            check(int(note.group(2)) == f.force_by(n), "%s: the last start it names is %d (%s)" % (n, f.force_by(n), note.group(2)))
            first = min(first or r.E, int(note.group(1)))
    if first is None or not check(r.clock.net.tip() < first < r.E, "the first start it names is still ahead (%s)" % first):
        return
    if not r.to(first - 1):
        return
    check(not r.spender(r.funding, 0).get("spent"), "nothing spends the funding before the height the notice names")
    last = {n: f.raw(n) for n in f.members}
    if not r.to(r.E + 12):
        return
    f.everyone("after the end date")
    for n in f.members:
        s = r.spender(*book.funding[n])
        want = L.CL.parse_tx(bytes.fromhex(last[n]))["txid"]
        check(s.get("spent") and s["txid"] == want, "%s's channel ends with the host's latest commitment, no older one" % n)
        check(s.get("spent") and s["status"]["block_height"] <= r.E - (B - 1), "%s: confirmed in time to be buried by E" % n)
    known = {r.funding, *(book.funding[n][0] for n in f.members), *(L.CL.parse_tx(bytes.fromhex(x))["txid"] for x in last.values())}
    root = r.spender(r.funding, 0).get("txid")
    check(f.sent("host") <= known | {root}, "the host sent the funding, the tree and the latest commitments, nothing else (%s)"
          % sorted(f.sent("host") - known - {root}))
    for n in f.members:
        check(f.sent(n) <= {root, *(x[0] for x in book.funding.values())}, "%s sent no commitment and no payout" % n)
    groups, expect = book.chain_forced(last, S.TREE_TXS, S.TREE_TX_FEE)
    ok, err = S.ledger(r, "payments", groups, expect)
    check(ok, "every satoshi of %d: %s %s" % (S.FUNDING_SAT, ", ".join("%s %d" % x for x in expect), err))
    check(sum(v for _, v in expect) == S.FUNDING_SAT, "the ledger's own groups add up to the funding")


def run_2_end(r, f):
    """The host gone, m2 locked: each member's own wallet sends the distribution at E."""
    owed = dict(f.book.bal)
    f.kill(f.host)
    f.gone.add("host")
    f.check_money("the host is gone")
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
        sent = {n for n in f.members if tx and tx in f.sent(n)}
        time.sleep(0.5)
    check(sent == set(f.members), "each member's own program sends the distribution, the locked one too (%s)" % sorted(sent))
    if not r.to(r.E + 12):
        return
    f.everyone("after the end date")
    S.end_without_host(r)
    share = (S.FUNDING_SAT - S.ANCHOR_SAT - S.DISTRIBUTION_FEE) // 3
    check(all(share >= b for b in owed.values()), "each member's share, %d or more, covers what it was owed, %s; the rest, %d, "
          "is what the host lost by staying away" % (share, owed, S.FUNDING_SAT - S.ANCHOR_SAT - S.DISTRIBUTION_FEE - sum(owed.values())))
    f.stop(f.members["m2"])
    f.start(f.members["m2"])
    f.everyone("m2 unlocked again")


def case(exe, work, rt, name, folder, host_stays):
    r = Run(exe, work, rt, name, folder)
    try:
        r.stop = None
        r.funding = S.form(r)
        if r.funding is None:
            S.stopped(r)
            return
        if not r.ok(not S.UNTIL, "the switch is open: put --until-payments for --until-the-switch in program/CMakeLists.txt"):
            return
        tx = chain_tx(rt, r.funding)
        r.funding = tx.get("txid", r.funding)
        S.funded(r, tx)
        if not r.ok(bury(rt, [p for _, p in r.all()], r.t), "it is buried, and every party is Live by its own chain view"):
            return
        if not S.restart_all(r):
            return
        f = Factory(r)
        f.places()
        f.check_money("%s: every balance 0" % name)
        if UNTIL_PAYMENTS:
            f.invoice("m1", 6000, refused="not_live")
            f.check_money("payments are shut")
        else:
            live = f.first_balances() and f.payments()
            if live:
                f.refusals()
            if r.ok(live, "every payment was made") and (not host_stays or after_the_stop_date(r, f)):
                (run_1_end if host_stays else run_2_end)(r, f)
        r.w.clean(name)
    finally:
        r.w.stop()
        kill_all(r.w.procs)


def main():
    global UNTIL_PAYMENTS
    a = [x for x in sys.argv[1:] if not x.startswith("--until-")]
    S.UNTIL, UNTIL_PAYMENTS = "--until-the-switch" in sys.argv, "--until-payments" in sys.argv
    if len(sys.argv) - 1 - len(a) != S.UNTIL + UNTIL_PAYMENTS or S.UNTIL and UNTIL_PAYMENTS:
        print("usage: one of --until-the-switch, --until-payments")
        return 2
    exe, work, bindir = os.path.abspath(a[0]), os.path.abspath(a[1]), a[2] if len(a) > 2 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    # Up to a shut lock the two runs are the same: one is enough.
    runs = (("1 the host stays", "stays", True), ("2 the host is gone", "gone", False))
    for name, folder, host_stays in runs[:1] if S.UNTIL or UNTIL_PAYMENTS else runs:
        sub = os.path.join(work, folder)
        os.makedirs(sub, exist_ok=True)
        rt = Regtest(bindir, sub)
        try:
            case(exe, sub, rt, name, folder, host_stays)
        finally:
            rt.stop()
    return check.result("program_solo_payments_regtest", work)


if __name__ == "__main__":
    sys.exit(main())
