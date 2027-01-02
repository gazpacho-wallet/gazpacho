#!/usr/bin/env python3
"""program_solo_payments_rehearsal: the payment steps of the stage 1 run (pay_steps.py) over the stand-in factory of
payments_harness.py, so that the steps are known to work without a node, in every run of CI.

    python3 -I solo_payments_rehearsal.py GAZPACHO_TEST WORK_DIR

It proves nothing about a real factory: --test-pay-live opens the channels, passes the gate and lifts the signers' cap,
so the two refusals a member's own cap gives are left out, and so are every block, date and end. The stand-in's host
charges no fee, and its least payment is 100 sat. The same steps, the same ledger and the same comparison as the run
otherwise, each member's own commitment read from its real journal with them, every key in it held to the words each
program was given: real signers derive them, by the code a real factory uses. Then the comparison itself:
the last true view with one thing altered at a time must be refused each time. And the one failure the run takes, the payment
the host's own restart cut, is planted as what it must not be: offered to the payee, and refused by it.
[MILESTONE-ONLY] MT-54: it goes with the stand-in; solo_payments_regtest.py replaces it.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pay_ledger as L  # noqa: E402
import pay_steps as P  # noqa: E402
import pay_wallet as PW  # noqa: E402
from gzp_harness import Checks  # noqa: E402
from pay_ledger_test import altered  # noqa: E402

check = Checks()
F_UNKNOWN = 0x400F          # GZ_PAY_F_INCORRECT_OR_UNKNOWN: the payee's own refusal
CHP_FUNDING = 1000500       # the stand-in leaf's channel output (core/node/chanpart.c)


class StandInWords(PW.Words):
    def pays(self, n, c, key):
        """The stand-in's K is no receive key: a channel key at c + 100 (program/chan_signer.c)."""
        return c is not None and key == PW.channel_keys(n, self.net, c + 100)["delayed"]


class StandIn(P.Steps):
    real, tiny, least = False, 100, 100

    def start(self, party, extra=()):
        return super().start(party, PW.entropy(party.name) + tuple(extra))

    def offered_then_refused(self):
        """The host, killed and back, offers m3 a payment m3 refuses: it knows nothing of its hash. m3 says so with a code of its
        own, so for this one payment that is the code the run takes, as if m3 had refused with the host's. Nothing has moved, and
        the run must fail for it all the same: by the numbers in the host's journal."""
        bad, real, made, code, (payer, payee, _, *kill) = [], self.check, self.invoice, P.F_TEMPORARY, P.KILLED[1]

        def strange(*a, **k):
            inv = made(*a, **k)
            return inv and bytes([inv[0] ^ 1]) + inv[1:]
        self.check = lambda cond, what: bool(cond) or bad.append(what) or False
        self.invoice, P.F_TEMPORARY = strange, F_UNKNOWN
        try:
            done = self.pay(payer, payee, 100, tuple(kill))
        finally:
            self.check, self.invoice, P.F_TEMPORARY = real, made, code
        last = self.book.entries[-1]
        self.check(not done and last[5] == "failed" and self.fail_codes.get(last[0]) == F_UNKNOWN and len(bad) == 2 and
                   "not yet offered" in bad[0] and "done in the payer's journal (failed)" in bad[1],
                   "planted, %s's payment offered to %s by the host that is back, and refused: the run fails for it, and for nothing else (%s)" % (payer, payee, bad))
        self.check_money("after the planted refusal")


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    f = StandIn(exe, work, check, [(n, 0) for n, _ in P.FIRST])
    try:
        f.start(f.host)
        for m in f.members.values():
            f.start(m)
        if f.open_channels():
            f.set_up(L.Book(f.members, CHP_FUNDING, 0, 0, StandInWords("signet")))
            f.identify()
            f.check_money("opened at zero")
            if check(f.first_balances() and f.payments(), "every payment was made"):
                f.refusals()
                check(f.make_room() and all(f.invoice(n, 100) for n in f.members), "after the refusals every member can ask for 100 once more")
                f.offered_then_refused()
            v = f.view()
            check(f.book.problems(v) == [], "the last view agrees with the ledger")
            for what, w in altered(v):
                check(f.book.problems(w), "the comparison sees %s" % what)
        for p in f.parties():
            check(f.stop(p) == 0, "%s stops cleanly" % p.proc.name)
    finally:
        f.stop_all()
    return check.result("program_solo_payments_rehearsal", f.logs)


if __name__ == "__main__":
    sys.exit(main())
