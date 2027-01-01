#!/usr/bin/env python3
"""The dates of run 1 (solo_payments_regtest.py), worked out from the end date E alone, and their test.

    python3 -I run_dates.py SOURCE_DIR          program_run_dates: no program and no node runs

spec/exit.md 4.4a gives each member's last start of the host's recovery (force_by) and the stop dates; spec/payment.md
PM-2, PM-6 and PM-12 give the last height at which a payment can still be sent: its expiry, tip + c + PAY_PAD, may not be
above the payer's force_by. Since c is 40 blocks and more, that is long before the stop dates, and before the host's
notice lets it start. steps() is the run's own timetable: each payment once at its last height, and once refused at the
next. problems() says why a timetable cannot be held; the test reads the constants from the sources and the lines there that
work the dates out (FORMULAS: as text, so a line written anew must be read by a person and put here), has the table of 4.4a
beside them, holds the timetable of every legal end date, and plants the first one this run had, which contradicted itself.

When the host may start: E is its tip at the proposal + F (36) + the terms' life and wind-down + 28, and the wind-down ends
counted from the funding's own block: with F unused the host may start from E - 63, with all of it used from E - 28. ONE block
parts a legal plan from a red run: the last payment tried, the host to m1, is refused at E - 64, so a start there fails it.
"""
import os
import re
import sys

A, B, M, M_HOST, PAY_STOP, PAY_PAD, NOTICE_LEAD = 6, 3, 14, 8, 6, 3, 144       # exit.md 4.3, payment.md PM-6, signet's
FUNDING_WITHIN = 36                                                      # a member's own condition (core/node/signslot.c)
DEPTH = {"m1": 1, "m2": 2, "m3": 2}                                      # one channel on the root, two a node below it
BEFORE_SHUT, AFTER = "passes", "too_close_to_end"


# the lines that work the dates out, each once in its file, blanks aside
FORMULAS = (
    ("core/exit/exit_force.c", "uint32_t last_safe = sub(end_height, (uint64_t)k->B - 1u, &bad);"),
    ("core/exit/exit_force.c", "uint32_t fb = sub(last_safe, n_host * k->A + k->M_host, &bad);"),
    ("core/exit/exit_force.c", "uint32_t sc = sub(fb, k->pay_stop, &bad);"),
    ("core/node/chanterms.c", "before = (uint64_t)t->B - 1u + (uint64_t)t->n * t->A + t->M + GZ_CT_PAY_STOP;"),
    ("core/node/chanterms.c", "if (member && t->stop_bound < t->stop_credit) return t->stop_bound;"),
    ("core/payment/pay_engine.c", "return (n + 1u) * A + (B ? B - 1u : 0u) + M;"),
    ("core/payment/pay_engine.c", "return gz_pay_final_delta(n, A, B, M_host) + A;"),
    ("core/payment/pay_engine.c", "return gz_pay_accept_delta(n, A, B, M_host) + A;"),
    ("core/payment/pay_payer.c", "else if (too_close(p, c, p->tip + inv->c + GZ_PAY_PAD)) w = GZ_PAY_WHY_TOO_CLOSE_TO_END;"),
    ("core/payment/pay_hostpay.c", "if (!dates_ok(p, c, p->tip + inv->c + GZ_PAY_PAD)) return GZ_PAY_WHY_TOO_CLOSE_TO_END;"),
)


def changed_formulas(read):
    """The lines of FORMULAS that are not in their file once; read(path) gives a file's text."""
    return [line for path, line in FORMULAS if " ".join(read(path).split()).count(" ".join(line.split())) != 1]


def force_by(e, d):
    """The last height the host may start at for a member at depth d: d tree steps, then the commitment."""
    return e - (B - 1) - (d + 1) * A - M_HOST


def host_stop(e, d):
    return force_by(e, d) - PAY_STOP


def own_stop(e, d):
    """The member's own: it counts M where the host counts M_host."""
    return host_stop(e, d) - (M - M_HOST)


def invoice_c(d):
    """min_final_cltv_delta an invoice asks (payment.md PM-2): the payee's path, the release margin and its slack."""
    return (d + 2) * A + (B - 1) + M_HOST + 2 * A


def last_pay(e, d_payer, d_payee, payer_is_host=False):
    """The last tip at which the payment is still sent. The host pays over the payee's own channel."""
    d = d_payee if payer_is_host else d_payer
    stop = host_stop(e, d) if payer_is_host else own_stop(e, d)
    return min(force_by(e, d) - invoice_c(d_payee) - PAY_PAD, stop - 1)


def end_bounds(tip, life_and_winddown, d_max):
    """(lowest, highest) E for a proposal at `tip`: the host's placement, exit.md 4.4a, with a funding in the next
    block; the member's own upper bound (core/tree/checks.c gz_tree_solo_end_height)."""
    return (tip + life_and_winddown + (B - 1) + (d_max + 1) * A + M_HOST,
            tip + FUNDING_WITHIN + life_and_winddown + (B - 1) + (d_max + 1) * A + M + 6)


def steps(e, depth):
    """[(height, payer, payee, what happens)], in order."""
    pairs = [("m2", "m3"), ("host", "m2"), ("host", "m3"), ("m1", "m2"), ("m3", "m1"), ("host", "m1")]
    out = []
    for payer, payee in pairs:
        h = last_pay(e, depth.get(payer), depth[payee], payer == "host")
        out += [(h, payer, payee, BEFORE_SHUT), (h + 1, payer, payee, AFTER)]
    return sorted(out, key=lambda s: s[0])


def problems(plan, e, depth, first_start):
    """Why the run cannot hold `plan` when the host may start from `first_start` on: a payment is refused for another
    reason (not_live) once a channel's output is spent, and the run has to stand below the start to see it begin."""
    out, seen = [], set()
    if not plan:
        out.append("nothing is tried")
    for h, payer, payee, what in plan:
        if h >= first_start:
            out.append("%s to %s at E - %d: the host may have started at E - %d" % (payer, payee, e - h, e - first_start))
        last = last_pay(e, depth.get(payer), depth[payee], payer == "host")
        if (what == BEFORE_SHUT) != (h <= last):
            out.append("%s to %s at E - %d %s, but the last height is E - %d" % (payer, payee, e - h, what, e - last))
        seen |= {(payer, payee, what)} if h in (last, last + 1) else set()
    for payer, payee in {(a, b) for _, a, b, _ in plan}:
        if not {(payer, payee, BEFORE_SHUT), (payer, payee, AFTER)} <= seen:
            out.append("%s to %s is not tried on both sides of its last height" % (payer, payee))
    if [s[0] for s in plan] != sorted(s[0] for s in plan):
        out.append("the heights do not go up")
    return out


def recovery_problems(e, depth, first_start):
    """Why the host's recovery, started at first_start, a step a block, cannot be buried by E."""
    out = []
    for n, d in depth.items():
        if first_start > force_by(e, d):
            out.append("%s: it may start at E - %d and no later than E - %d" % (n, e - first_start, e - force_by(e, d)))
        if first_start + d + 1 > e - (B - 1):
            out.append("%s's commitment cannot be buried by E" % n)
    return out


def first_form(e, depth):
    """The timetable this run had first: everything tried once at the last member's stop date, and nothing before it."""
    at = max(host_stop(e, d) for d in depth.values())
    pairs = (("m1", "m2"), ("m2", "m3"), ("m3", "m1"), ("host", "m2"), ("host", "m3"), ("host", "m1"))
    return [(at, a, b, AFTER) for a, b in pairs]


def main():
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from gzp_harness import Checks
    check, src = Checks(), sys.argv[1]

    def find(path, pattern):
        with open(os.path.join(src, path), encoding="utf-8") as f:
            m = re.search(pattern, f.read())
        return tuple(int(x) for x in m.groups()) if m else None

    check(find("core/tree/include/gazpacho/tree.h", r"define GZ_EXIT_SIGNET_INIT \{ (\d+), (\d+), (\d+), (\d+) \}") == (A, B, M, M_HOST),
          "A, B, M and M_host are the tree's")
    check(find("core/exit/exit_force.c", r"k->B = (\d+); k->A = (\d+); k->M_host = (\d+);[^\n]* k->pay_stop = (\d+);") ==
          (B, A, M_HOST, PAY_STOP), "and the host's forcing plan's, with its PAY_STOP")
    for path, name, want in (("core/node/chanterms.h", "GZ_CT_PAY_STOP", PAY_STOP), ("core/payment/include/gazpacho/payment.h", "GZ_PAY_PAD", PAY_PAD),
                             ("core/exit/include/gazpacho/exit_force.h", "GZ_XF_FORCE_NOTICE_LEAD", NOTICE_LEAD)):
        check(find(path, r"define %s (\d+)u" % name) == (want,), "%s is %d" % (name, want))
    check(find("core/node/signslot.c", r"cond->funding_deadline_blocks = (\d+);") == (FUNDING_WITHIN,), "a funding within %d" % FUNDING_WITHIN)
    def read(path):
        with open(os.path.join(src, path), encoding="utf-8") as f:
            return f.read()

    check(changed_formulas(read) == [], "the sources work the dates out by the formulas used here (%s)" % changed_formulas(read))
    for what, old, new in (("FINAL_SLACK dropped from the invoice", "M_host) + A;   /* FINAL_SLACK", "M_host);   /* FINAL_SLACK"),
                           ("the member's own stop counted with M_host", "t->A + t->M + GZ_CT", "t->A + t->M_host + GZ_CT"),
                           ("a step more for the host's last start", "n_host * k->A + k->M_host, &bad);", "(n_host + 1u) * k->A + k->M_host, &bad);"),
                           ("the expiry's pad dropped", "inv->c + GZ_PAY_PAD)) w", "inv->c)) w")):
        check(len(changed_formulas(lambda path: read(path).replace(old, new))) >= 1, "planted in the sources, %s: refused" % what)
    # the table of exit.md 4.4a, copied: force_by, stop_credit, placement, min_final_cltv_delta for the members' own route
    for d, row in ((1, (22, 28, 22, 34)), (2, (28, 34, 28, 40)), (3, (34, 40, 34, 46)), (4, (40, 46, 40, 52))):
        check(row == (-force_by(0, d), -host_stop(0, d), (B - 1) + (d + 1) * A + M_HOST, (d + 2) * A + (B - 1) + M),
              "depth %d: the dates worked out here are the table's (%s)" % (d, row))

    # worked by hand, as heights before E
    hand = {("m2", "m3"): 77, ("host", "m2"): 77, ("host", "m3"): 77, ("m1", "m2"): 71, ("m3", "m1"): 71, ("host", "m1"): 65}
    got = {(a, b): -h for h, a, b, what in steps(0, DEPTH) if what == BEFORE_SHUT}
    check(got == hand and (invoice_c(1), invoice_c(2)) == (40, 46), "worked by hand: the last payments at E - 77, E - 71 and E - 65 (%s)" % got)
    check([-own_stop(0, d) for d in (1, 2)] == [34, 40], "worked by hand: the members' own stop dates, E - 34 and E - 40")

    # the run's timetable at every end date and every start a legal plan has
    bad = []
    for e in range(400, 900):
        for start in range(e - 64 + 1, force_by(e, 2) + 1):
            bad += problems(steps(e, DEPTH), e, DEPTH, start) + recovery_problems(e, DEPTH, start)
    check(not bad, "the run's timetable holds for every start from E - 63 to E - 28 (%s)" % bad[:2])
    low, high = end_bounds(110, 288, 2)
    check((low, high) == (110 + 288 + 28, 110 + 36 + 288 + 34 + 6) and low - 77 - 110 > 200,
          "and from the earliest legal E there are 200 blocks and more for the payments before it")
    check(low - 288 > 110 and low - 28 - NOTICE_LEAD > 110 + 60, "the notice's %d blocks fit before the earliest wind-down too" % NOTICE_LEAD)

    # planted
    old = problems(first_form(1000, DEPTH), 1000, DEPTH, force_by(1000, 2))
    check(any("may have started" in p for p in old), "planted, the first form: it stands at the host's own start (%s)" % old[:1])
    check(any("both sides" in p for p in old), "planted, the first form: no last height is tried")
    for what, move in (("a block late", 1), ("a block early", -1)):
        plan = [(h + move, a, b, w) for h, a, b, w in steps(1000, DEPTH)]
        check(problems(plan, 1000, DEPTH, 972), "planted, every step %s: refused" % what)
    check(problems(steps(1000, DEPTH), 1000, DEPTH, 1000 - 64), "planted, a host that may start at E - 64: refused")
    check(problems([], 1000, DEPTH, 972), "planted, a timetable with nothing in it: refused")
    check(recovery_problems(1000, DEPTH, 973) and recovery_problems(1000, {"m1": 1}, 997), "planted, a start too late: refused")
    return check.result("program_run_dates", ".")


if __name__ == "__main__":
    sys.exit(main())
