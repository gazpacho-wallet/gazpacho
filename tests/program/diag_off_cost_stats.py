#!/usr/bin/env python3
"""DG-T6a's wall-clock bound, checked on its own (diag_bench.sign_bound;
spec/diagnostics.md 10.4 rule 1, D-offcost-4). No program is run. Since
D-chat-38 the bound is reported by the nightly wall-clock report
(diag_off_cost.py --timing=report), not a merge gate: it is still printed, so
it must still mean what it says.

    python3 -I diag_off_cost_stats.py

1. sign_rank against the binomial tail it claims, for every round count
   from 10 to 60: the k-th smallest of n is a lower bound at 1 - alpha.
2. The stated false-failure rate, by simulation (a fixed seed): per-round
   excesses whose true median is exactly the 1 % floor, under normal noise
   and under heavy-tailed noise (Cauchy, the shape of a round a preempted
   step still disturbs), fail at most at alpha plus the simulation's own
   error.
3. Power: a 400 ns cost on a 4.5 us step (+8.9 %, as measured with the
   deliberate cost) is caught under the per-round spread measured on a busy
   server (3 %); a cost within the floor is not.
4. The rare-step quantity (diag_off_cost.rare_state, as the nightly report
   decides it: all its rounds pooled, one look; PR 417's statistic,
   D-offm1-4): perm_upper against the binomial tail and brute force; with no
   OFF cost, the long steps that used their CPU fall on either build alike
   (Poisson per build per round, from none to 3 a round, the loaded
   server's), and it fails at most at alpha; with 1 step in 1,000 (and 1 in
   64) made 2.5 ms dearer on OFF (about 650 steps a build a round), it is
   caught.
"""
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diag_bench import binom_upper, perm_upper, sign_bound, sign_rank  # noqa: E402
from diag_off_cost import REPORT_ROUNDS, rare_add, rare_new, rare_state  # noqa: E402
from gzp_harness import Checks  # noqa: E402

check = Checks()
ALPHA, FLOOR, ROUNDS = 0.001, math.log1p(0.01), 24


def tail(n, k):
    """P(Binomial(n, 1/2) <= k)."""
    return sum(math.comb(n, i) for i in range(k + 1)) / 2 ** n


def fails(diffs):
    return sign_bound(diffs, ALPHA)[2] > FLOOR


def rate(gen, trials, rng):
    return sum(fails([gen(rng) for _ in range(ROUNDS)]) for _ in range(trials)) / trials


def main():
    ok = True
    for n in range(10, 61):
        k = sign_rank(n, ALPHA)
        ok &= k >= 1 and tail(n, k - 1) <= ALPHA < tail(n, k)
    check(ok, "sign_rank(n, 0.001) is the largest k with P(Bin(n, 1/2) <= k - 1) <= 0.001, n = 10 to 60")
    check(sign_rank(ROUNDS, ALPHA) == 5, "24 rounds: the 5th smallest is the bound (fails at 20 rounds over the floor)")
    check(sign_rank(9, ALPHA) == 0, "9 rounds cannot bound at 0.001 (the test refuses fewer than 10)")

    rng = random.Random(20261224)
    trials = 20000
    slack = 3 * math.sqrt(ALPHA / trials) + 1.0 / trials  # the simulation's own error, three standard errors
    normal = rate(lambda r: FLOOR + r.gauss(0, 0.03), trials, rng)
    check(normal <= ALPHA + slack, "true median at the floor, normal noise (3 %%): %.4f %% failed, at most %.2f %%" %
          (100 * normal, 100 * ALPHA))
    cauchy = rate(lambda r: FLOOR + 0.03 * math.tan(math.pi * (r.random() - 0.5)), trials, rng)
    check(cauchy <= ALPHA + slack, "true median at the floor, Cauchy noise: %.4f %% failed, at most %.2f %%" %
          (100 * cauchy, 100 * ALPHA))
    zero = rate(lambda r: r.gauss(0, 0.03), trials, rng)
    check(zero <= ALPHA / 10 + slack, "no cost at all: %.4f %% failed" % (100 * zero))

    power = rate(lambda r: math.log1p(0.089) + r.gauss(0, 0.03), 2000, rng)
    check(power >= 0.99, "a +8.9 %% cost (400 ns on a 4.5 us step), 3 %% spread: caught in %.1f %% of runs" %
          (100 * power))
    within = rate(lambda r: math.log1p(0.005) + r.gauss(0, 0.03), 2000, rng)
    check(within <= 0.01, "a +0.5 %% excess (within the floor): failed in %.2f %% of runs" % (100 * within))

    def poisson(r, mu):
        k, p, t = 0, math.exp(-mu), r.random()
        c = p
        while t > c:
            k += 1
            p *= mu / k
            c += p
        return k

    def rare_run(r, noise, extra, step_us=5000, heavy_us=2500):
        """One report's rare-step outcome over REPORT_ROUNDS rounds: per round, compiled out's long CPU steps
        Poisson(noise), OFF's Poisson(noise) plus Poisson(extra) of heavy_us; the noise steps' times drawn from
        300 us to 3 ms (log-uniform: the machine's own long steps, as long as the injected ones at their top);
        step_us, compiled out's step time per round (two processes)."""
        st = rare_new()

        def noise_steps():
            return [int(300 * 10 ** r.random()) for _ in range(poisson(r, noise))]
        for _ in range(REPORT_ROUNDS):
            rare_add(st, noise_steps() + [heavy_us] * poisson(r, extra), noise_steps(), step_us)
        return rare_state(st["a_steps"], st["b_steps"], st["out_us"], need_p=False)[0]

    # perm_upper against the binomial it reduces to with equal values, and
    # against brute force on small sets.
    ok = all(abs(perm_upper([500] * a, [500] * b) - binom_upper(a, a + b)) < 1e-12
             for a in range(0, 12) for b in range(0, 12))
    for _ in range(300):
        a = [rng.randint(1, 30) * 100 for _ in range(rng.randint(0, 6))]
        b = [rng.randint(1, 30) * 100 for _ in range(rng.randint(0, 6))]
        allv, s = a + b, sum(a)
        brute = sum(sum(v for i, v in enumerate(allv) if m >> i & 1) >= s for m in range(2 ** len(allv)))
        ok &= abs(perm_upper(a, b) - brute / 2 ** len(allv)) < 1e-12 if a else perm_upper(a, b) == 1.0
    check(ok, "perm_upper: the binomial tail when every value is equal; the exact split count on 300 small sets")
    # The simulations' short cut (rare_state need_p=False) decides as the exact bound does.
    same = 0
    for i in range(600):
        na, nb = rng.randint(0, 60), rng.randint(0, 60)
        a = [int(300 * 10 ** rng.random()) for _ in range(na)] + [2500] * rng.randint(0, 3 * (i % 7))
        b = [int(300 * 10 ** rng.random()) for _ in range(nb)]
        out_us = rng.choice((5000, 160000, 400000))
        alpha = rng.choice((ALPHA, 0.01, 0.2))
        same += rare_state(a, b, out_us, alpha)[0] == rare_state(a, b, out_us, alpha, need_p=False)[0]
    check(same == 600, "rare steps: the simulations' short cut (symmetry, Hoeffding's bound) decides as the exact "
          "bound does on %d of 600 random sets" % same)
    for noise in (0.0, 0.1, 1.0, 3.0):
        trials = 10000
        f = sum(rare_run(rng, noise, 0.0) == "fail" for _ in range(trials)) / trials
        check(f <= ALPHA + 3 * math.sqrt(ALPHA / trials) + 1.0 / trials, "rare steps, no OFF cost, %.1f long CPU "
              "steps a build a round: %.4f %% failed, at most %.2f %%" % (noise, 100 * f, 100 * ALPHA))
    for what, extra, noise, want in (("1 step in 1,000 made 2.5 ms dearer", 0.65, 0.1, 0.80),
                                     ("1 step in 64 made 2.5 ms dearer", 10.0, 0.1, 0.999),
                                     ("1 step in 64 made 2.5 ms dearer, loaded", 10.0, 3.0, 0.999)):
        c = sum(rare_run(rng, noise, extra) == "fail" for _ in range(2000)) / 2000
        check(c >= want, "rare steps, %s (%.1f long CPU steps a round besides): caught in %.1f %% of runs (at "
              "least %.1f %%)" % (what, noise, 100 * c, 100 * want))
    return check.result("diag_off_cost_stats", "-")


if __name__ == "__main__":
    sys.exit(main())
