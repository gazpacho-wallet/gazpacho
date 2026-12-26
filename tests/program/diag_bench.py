"""The ping workload and the statistics DG-T6a and DG-T6b share
(spec/diagnostics.md 10.2, 16). Test side only, standard library only.

run_pings() starts a host and a member of one gazpacho-test binary that
exchange test pings over loopback; at their stop (SIGTERM) each prints its
"diag-overhead" line (test builds, executor.c): the steps and their time
with their hooks, the journal appends and their time with their syncs and
hooks, the journal table's syncs and their time, and the trace records made.
The two processes' figures are summed. Each also prints its "diag-quantiles"
(the median of each duration, ns) and "diag-off-work" (DG-T6a's
deterministic guard: hook scopes, and the work counted in them with the mode
off) lines, kept per process under "procs".

sign_bound() is DG-T6a's decision: a distribution-free confidence bound on
the median of per-round paired differences (diag_off_cost.py).
"""
import math
import os
import re
import shutil
import signal
import statistics
import time

from gzp_harness import Proc, kill_all

PINGS = 200
COMMON = ["--no-chain", "--no-interface", "--handshake-ms", "3000", "--recv-ms", "3000", "--send-ms", "3000",
          "--reconnect-ms", "100", "--max-per-address", "0"]
LINE = (r"diag-overhead steps=(\d+) step_us=(\d+) saves=(\d+) save_us=(\d+) syncs=(\d+) sync_us=(\d+)"
        r" entries=(\d+)")
KEYS = ("steps", "step_us", "saves", "save_us", "syncs", "sync_us", "entries")
# DG-T6a's per-process figures (test builds, executor.c): quantiles of each
# duration in ns, and the deterministic guard's counts.
QLINE = r"diag-quantiles ((?:\w+=\d+ ?)+)"
BLINE = r"diag-build checker=(\w+)"
WLINE = r"diag-off-work ((?:\w+=\d+ ?)+)first=(\S+) first_both=(\S+)"
# Where the shared code sits in its page (DG-T6a's placements: diag_off_cost.py).
LLINE = r"diag-layout node=(\d+)"
# DG-T6a's rare-step figures (test_work.c, printed at the process's end):
# the steps of 40 medians and more, and those of them that used CPU for at
# least half their wall time (not preempted), with their time.
RLINE = r"diag-rare ((?:\w+=\d+ ?)+)"
RSLINE = r"diag-rare-steps us=([\d,]*)"


# DG-T6a's per-process location of each quantity (ns): the median, which a
# step the scheduler preempted does not move.
LOCATION = {"step": lambda p: p["q"] and p["q"]["step_q50"], "save": lambda p: p["q"] and p["q"]["save_q50"],
            "sync": lambda p: p["q"] and p["q"]["sync_q50"]}


def _fields(text):
    return {k: int(v) for k, v in (f.split("=") for f in text.split())}


def run_pings(exe, work, logs, mode, tag, pings=PINGS, ping_ms=5):
    """{'step': us per step, 'save': us per append, 'sync': us per sync,
    'entries_per_step', plus the raw sums}, or None if the run did not
    measure (too few steps, appends or syncs, or a process missing)."""
    hdir, mdir = os.path.join(work, tag + "-h"), os.path.join(work, tag + "-m")
    common = COMMON + ["--test-pings", str(pings), "--test-ping-ms", str(ping_ms)]
    procs = []
    try:
        h = Proc(tag + "-host", [exe, "--data-dir", hdir, "--role", "host", "--listen", "127.0.0.1:0", "--name", "h",
                                 "--diagnostics=" + mode] + common, logs)
        procs.append(h)
        k = h.wait_for(r"host key=([0-9a-f]{66})")
        port = h.wait_for(r"listening address=127\.0\.0\.1:(\d+)")
        if not k or not port:
            return None
        m = Proc(tag + "-member", [exe, "--data-dir", mdir, "--role", "member", "--name", "m", "--connect",
                                   "%s@127.0.0.1:%s" % (k.group(1), port.group(1)), "--diagnostics=" + mode] + common,
                 logs)
        procs.append(m)
        # The first side to finish its pings says so and closes the link,
        # which ends the other's; either line ends the workload.
        end = time.time() + 60 + pings * ping_ms / 1000
        while not (h.find(r"pings-done")[1] or m.find(r"pings-done")[1]):
            if time.time() > end:
                return None
            time.sleep(0.05)
        time.sleep(0.5)
        tot = dict.fromkeys(KEYS, 0)
        procs_figs = {}
        for role, p in (("member", m), ("host", h)):
            p.p.send_signal(signal.SIGTERM)
            p.exit_code(30)
            o = p.find(LINE)[1]
            if not o:
                return None
            for i, key in enumerate(KEYS):
                tot[key] += int(o.group(i + 1))
            q, w, b, lo = p.find(QLINE)[1], p.find(WLINE)[1], p.find(BLINE)[1], p.find(LLINE)[1]
            rr, rs = p.find(RLINE)[1], p.find(RSLINE)[1]
            procs_figs[role] = {"q": _fields(q.group(1)) if q else None, "checker": b.group(1) if b else None,
                                "layout": int(lo.group(1)) if lo else None,
                                "work": (dict(_fields(w.group(1)), first=w.group(2), first_both=w.group(3)) if w
                                         else None),
                                "rare": (dict(_fields(rr.group(1)), steps=[int(x) for x in rs.group(1).split(",") if x])
                                         if rr and rs else None),
                                "step_us": int(o.group(2))}
        if tot["steps"] < 100 or tot["saves"] < 20 or tot["syncs"] < 20:
            return None
        r = dict(tot)
        r["step"] = tot["step_us"] / tot["steps"]
        r["save"] = tot["save_us"] / tot["saves"]
        r["sync"] = tot["sync_us"] / tot["syncs"]
        r["entries_per_step"] = tot["entries"] / tot["steps"]
        r["procs"] = procs_figs
        return r
    finally:
        kill_all(procs)
        shutil.rmtree(hdir, ignore_errors=True)
        shutil.rmtree(mdir, ignore_errors=True)


def binom_upper(a, n):
    """P(Binomial(n, 1/2) >= a): the exact one-sided p-value of a of n
    events falling on one side when each falls on either with
    probability 1/2."""
    return sum(math.comb(n, k) for k in range(a, n + 1)) / 2 ** n if n else 1.0


def perm_upper(a, b, unit=10):
    """P(sum of a random half-split >= sum(a)): each value of a + b falls on
    a's side or b's with probability 1/2, independently; the exact chance
    that a's side sums to at least what a does. The values are first put in
    units of `unit` (us), rounded to the nearest, the same for every value
    whichever side it is on (so the bound is exact for the rounded values).
    The generating function prod(1 + x^v), its coefficients packed in one
    integer."""
    va = [(v + unit // 2) // unit for v in a]
    vb = [(v + unit // 2) // unit for v in b]
    s = sum(va)
    if not a or s <= 0:
        return 1.0
    vals = [v for v in va + vb if v > 0]
    nb = len(vals) // 8 + 1  # bytes per coefficient: each at most 2^len(vals)
    w = 8 * nb
    g = 1
    for v in vals:
        g += g << (v * w)
    top = sum(vals)
    raw = (g >> (s * w)).to_bytes((top - s + 1) * nb, "little")  # coefficients s .. top, read once each
    hit = sum(int.from_bytes(raw[i:i + nb], "little") for i in range(0, len(raw), nb))
    return hit / 2 ** len(vals)


def sign_rank(n, alpha):
    """The largest k with P(Binomial(n, 1/2) <= k - 1) <= alpha (0 if none):
    the k-th smallest of n independent paired differences is a lower
    confidence bound, at 1 - alpha, of their median (the sign test), and the
    k-th largest an upper one. Distribution-free: no normal noise assumed."""
    c, k = 0.0, 0
    while k <= n:
        c += math.comb(n, k) / 2 ** n
        if c > alpha:
            return k
        k += 1
    return n


def sign_bound(diffs, alpha):
    """(k, the median, the lower bound, the upper bound) of the per-round
    differences, at 1 - alpha each (sign_rank)."""
    d = sorted(diffs)
    k = sign_rank(len(d), alpha)
    if k == 0:
        return 0, statistics.median(d), float("-inf"), float("inf")
    return k, statistics.median(d), d[k - 1], d[len(d) - k]


def wanted(line):
    """The figures of a diag-overhead line as a dict (for the trend file)."""
    m = re.search(LINE, line)
    return {k: int(m.group(i + 1)) for i, k in enumerate(KEYS)} if m else None
