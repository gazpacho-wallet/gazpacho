#!/usr/bin/env python3
"""DG-T6a's decision rule, checked on its own (diag_bench.sign_bound;
spec/diagnostics.md 10.4 rule 1, D-offcost-4). No program is run.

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
4. The early stop (diag_off_cost.decided): on 20,000 random sequences of
   rounds (excesses around the floor, so both outcomes occur), the outcome at
   the round the test stops is the full 24 rounds' outcome, every time.
"""
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diag_bench import sign_bound, sign_rank  # noqa: E402
from diag_off_cost import decided  # noqa: E402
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

    same, stops = 0, []
    for i in range(20000):
        mu = FLOOR + rng.choice((-0.02, 0.0, 0.01, 0.03))
        d = [mu + rng.gauss(0, 0.03) for _ in range(ROUNDS)]
        full = "fail" if fails(d) else "pass"
        n = next(n for n in range(1, ROUNDS + 1) if decided(d[:n], ROUNDS, ROUNDS - sign_rank(ROUNDS, ALPHA) + 1))
        stops.append(n)
        same += decided(d[:n], ROUNDS, ROUNDS - sign_rank(ROUNDS, ALPHA) + 1) == full
    check(same == 20000, "the early stop's outcome is the full 24 rounds' in %d of 20000 sequences (stopped after "
          "%.1f rounds on average)" % (same, sum(stops) / len(stops)))
    return check.result("diag_off_cost_stats", "-")


if __name__ == "__main__":
    sys.exit(main())
