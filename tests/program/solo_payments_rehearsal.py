#!/usr/bin/env python3
"""program_solo_payments_rehearsal: the payment steps of the stage 1 run (pay_steps.py) over the stand-in factory of
payments_harness.py, so that the steps are known to work before a real factory exists.

    python3 -I solo_payments_rehearsal.py GAZPACHO_TEST WORK_DIR

It proves nothing about a real factory: --test-pay-live opens the channels, passes the gate and lifts the signers' cap,
so the two refusals a member's own cap gives are left out, and so are every block, date and end. The stand-in's host
charges no fee, and its least payment is 100 sat. The same steps, the same ledger and the same comparison as the run
otherwise, each member's own commitment read from its real journal with them, every key in it held to the words each
program was given: real signers derive them, by the code a real factory uses. Then the comparison itself:
the last true view with one thing altered at a time must be refused each time.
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
CHP_FUNDING = 1000500       # the stand-in leaf's channel output (core/node/chanpart.c)


class StandInWords(PW.Words):
    def pays(self, n, c, key):
        """The stand-in's K is no receive key: a channel key at c + 100 (program/chan_signer.c)."""
        return c is not None and key == PW.channel_keys(n, self.net, c + 100)["delayed"]


class StandIn(P.Steps):
    real, tiny, least = False, 100, 100

    def start(self, party, extra=()):
        return super().start(party, PW.entropy(party.name) + tuple(extra))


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
