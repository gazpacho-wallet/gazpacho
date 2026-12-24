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
5. The rare-step quantity (diag_off_cost.rare_round, the same code the test
   runs, early pass included): with no OFF cost, the long steps that used
   their CPU fall on either build alike (Poisson per build per round, from
   none to 3 a round, the loaded server's), and it fails at most at alpha;
   with 1 step in 1,000 (and 1 in 64) made 2.5 ms dearer on OFF (about 650
   steps a build a round, as measured), it is caught.
"""
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diag_bench import binom_upper, perm_upper, sign_bound, sign_rank  # noqa: E402
from diag_off_cost import RARE_ROUNDS, decided, rare_new, rare_round  # noqa: E402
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

    def poisson(r, mu):
        k, p, t = 0, math.exp(-mu), r.random()
        c = p
        while t > c:
            k += 1
            p *= mu / k
            c += p
        return k

    def rare_run(r, noise, extra, step_us=5000, heavy_us=2500):
        """One run's rare-step outcome: per round, compiled out's long CPU
        steps Poisson(noise), OFF's Poisson(noise) plus Poisson(extra) of
        heavy_us; the noise steps' times drawn from 300 us to 3 ms
        (log-uniform: the machine's own long steps, as long as the injected
        ones at their top); step_us, compiled out's step time per round (two
        processes)."""
        st = rare_new()

        def noise_steps():
            return [int(300 * 10 ** r.random()) for _ in range(poisson(r, noise))]
        for n in range(RARE_ROUNDS):
            a = noise_steps() + [heavy_us] * poisson(r, extra)
            rare_round(st, n, a, noise_steps(), step_us)
            if st["state"]:
                break
        return st["state"]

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
    for noise in (0.0, 0.1, 1.0, 3.0):
        trials = 10000
        f = sum(rare_run(rng, noise, 0.0) == "fail" for _ in range(trials)) / trials
        check(f <= ALPHA + 3 * math.sqrt(ALPHA / trials) + 1.0 / trials, "rare steps, no OFF cost, %.1f long CPU steps a build a round: %.4f %% failed, at "
              "most %.2f %%" % (noise, 100 * f, 100 * ALPHA))
    for what, extra, noise, want in (("1 step in 1,000 made 2.5 ms dearer", 0.65, 0.1, 0.80),
                                     ("1 step in 64 made 2.5 ms dearer", 10.0, 0.1, 0.999),
                                     ("1 step in 64 made 2.5 ms dearer, loaded", 10.0, 3.0, 0.999)):
        c = sum(rare_run(rng, noise, extra) == "fail" for _ in range(2000)) / 2000
        check(c >= want, "rare steps, %s (%.1f long CPU steps a round besides): caught in %.1f %% of runs (at "
              "least %.1f %%)" % (what, noise, 100 * c, 100 * want))
    return check.result("diag_off_cost_stats", "-")


if __name__ == "__main__":
    sys.exit(main())
