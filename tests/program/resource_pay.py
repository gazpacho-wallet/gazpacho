#!/usr/bin/env python3
"""Resource limits of the large-factory tests (docs/full-scope/05-member-cap.md
11.4; docs/TESTING.md, "Resource limits"): what a member and the host grow by
per payment, measured on the real programs, and checked against the limits
proposed there.

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers. The limits are proposals (tagged [P] in 05 11.4) until
the owner confirms them.

Three programs, as pay_live.py: two members (A and B) and the host, each
member's channel opened with an opening balance of FUND sat, no chain
(--no-chain, --test-pay-live, test builds only). Then N payments of AMOUNT
sat, alternating A to B and B to A, so both members pay and receive equally
and every payment is above dust (its HTLC is an output with its own penalty).
After each payment both payers' and payees' balances are read on both ends;
every CHECK_EVERY payments, and at the end, all four ends are asserted to the
sat.

Measured per program, from the first payment to the last (so the opening is
left out): the data folder's bytes (and the journal's alone), the bytes and
calls the program wrote (/proc/<pid>/io wchar and syscw: files, the log and
the sockets together), its processor time (/proc/<pid>/stat), its peak
resident memory (VmHWM), and, from its own log lines, the host revocations a
member took (chan-revoked) and the penalties they carry.

Then each per-payment figure is projected to 1,000 and 10,000 payments per
member and to 3, 16, 32 and 64 members (the host routes n.P/2 payments when
each of n members makes P), printed as a table, and checked against the
limits below. A limit that today's code is known to pass at a size it cannot
yet run (the host has 4 channels: GZ_NODE_MAX_CHANNELS) is printed as
"projected"; a limit the code is known NOT to meet is listed in KNOWN_OVER
with the piece that fixes it, and the test asserts it is still over: when a
fix lands, the test says so, and the entry moves to the checked limits (never
the other way).

Usage: resource_pay.py <gazpacho-test> <workdir> [--payments N] [--batch K] [--report FILE] [--to-cap]
  --batch K payments in flight at once (1 to 12, the channel's limit each way;
            default 1): the long run uses it to reach the cap in its budget
  --to-cap  (the long run, deep checks) keep paying until the member's
            penalty file is full, then assert the refusal: payments stop with
            409 not_live, the balances exact on all four ends, nothing lost.
"""
import os
import shutil
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import composite as C  # noqa: E402
from gzp_harness import Checks, Proc, cmd, kill_all, peer_id  # noqa: E402

check = Checks()
FUND = 300000          # sat: each member's opening balance (tests only, CHP_CMD_OPEN field 30)
AMOUNT = 1000          # sat a payment: above dust, so each HTLC is an output with a penalty
CHECK_EVERY = 10
CAL_POLLS = 10         # status calls measured to subtract the test's own polling
GZ_PAY_MAX_INV = 16    # core/payment/include/gazpacho/payment.h: invoice slots a member keeps
u64 = lambda v: struct.pack(">Q", v)  # noqa: E731

MiB = 1 << 20
GiB = 1 << 30
MEMBERS = (3, 16, 32, 64)
PAYMENTS = (1000, 10000)

# ---- code facts (each with its source); the C test resource_sizes pins them too ----
JOURNAL_SOFT = 768 * MiB     # ports/storage/journal.h GZ_JOURNAL_SOFT_LIMIT: new lobbies refused
JOURNAL_HARD = 1 * GiB       # GZ_JOURNAL_HARD_LIMIT: the node stops, "storage full"
CHW_MAX_ENTRIES = 4096       # core/channel/include/gazpacho/channel_watch.h: revoked host states a member holds
CHW_MAX_PEN = 5120           # their penalties together
STATE_BLOB = 11264           # spec/channel.md 11.2, the Slice 2 profile (R_rungs 1): one state blob a revocation
BACKUP_BLOB_MIN = 1024       # spec/watchtower.md 2.4: a backup blob a revocation, padded to >= 1 KiB

# ---- the proposed limits (05-member-cap.md 11.4, [P], owner to confirm) ----
# A "small machine" is 4 GB of memory, 2 cores and a 32 GB disk shared with
# everything else the person runs.
LIMITS = {
    # name: (what, bound)
    "LM-1": ("member program, peak resident memory", 256 * MiB),
    "LM-1s": ("member program, peak memory at a start after 10,000 payments (journal read whole, twice)", 256 * MiB),
    "LM-2": ("host program, peak resident memory at 64 members", 1 * GiB),
    "LD-1": ("member data folder after 10,000 payments", 512 * MiB),
    "LD-2": ("member journal stays below the soft limit for 10,000 payments", JOURNAL_SOFT),
    "LD-3": ("host journal stays below the soft limit, 64 members x 1,000 payments", JOURNAL_SOFT),
    "LW-1": ("member bytes written per payment (disk wear)", 512 * 1024),
    "LW-2": ("member write calls per payment", 200),
    "LT-1": ("member processor time per payment, ms", 100),
    "LT-2": ("host processor time per routed payment, ms", 100),
    "LT-3": ("member start (channel resumed) after 10,000 payments, s", 60),
    "LP-1": ("payments a member's channel carries before its penalty file is full", 10000),
    "LR-1": ("tower bytes a member uploads per payment", 64 * 1024),
}
# Limits today's code is known not to meet, each with what fixes it. The test
# asserts each is still over; a fix makes the test fail here until the entry
# is moved to the checked set (05-member-cap.md 11.4 says which).
KNOWN_OVER = {
    "LD-2": "journal compaction and snapshots (spec/journal.md open point 2): the journal is append-only "
            "and every payment appends whole payment and channel records",
    "LD-1": "the same compaction (the data folder is mostly the journal)",
    "LD-3": "the same compaction; and the host saves its whole payment record (gz_pay_persist_t) with "
            "every batch (core/node/chanpart.c pay_apply: always for the host, H22)",
    "LM-1s": "the same compaction, or a start that does not hold the whole journal (ports/storage/journal.c "
             "read_device and the decryption buffer)",
    "LW-1": "the payment record saved whole with every batch: 129,272 bytes since #285 (65,528 before, when a "
            "member wrote 357 KB a payment); per-record saves or compaction",
    "LP-1": "penalty-file compaction or a larger file (channel_watch.h GZ_CHW_MAX_ENTRIES 4,096): "
            "the member's channel stops taking payments when it is full",
}


def proc_stats(p):
    """The program's counters now: wchar, syscw, cpu (s), hwm (bytes)."""
    pid = p.p.pid
    out = {}
    try:
        with open("/proc/%d/io" % pid) as f:
            for line in f:
                k, v = line.split(":")
                out[k.strip()] = int(v)
        with open("/proc/%d/stat" % pid) as f:
            st = f.read().rsplit(")", 1)[1].split()
        tick = os.sysconf("SC_CLK_TCK")
        out["cpu"] = (int(st[11]) + int(st[12])) / tick
        with open("/proc/%d/status" % pid) as f:
            for line in f:
                if line.startswith(("VmHWM:", "VmRSS:")):
                    out[line.split(":")[0]] = int(line.split()[1]) * 1024
    except OSError:
        pass
    return out


def folder_bytes(path):
    total, journal = 0, 0
    for root, _, files in os.walk(path):
        for name in files:
            try:
                n = os.path.getsize(os.path.join(root, name))
            except OSError:
                continue
            total += n
            if name == "journal.gzj":
                journal += n
    return total, journal


def sample(p, folder):
    s = proc_stats(p)
    s["folder"], s["journal"] = folder_bytes(folder)
    return s


def main():
    args = sys.argv[1:]
    if len(args) < 2:
        print(__doc__)
        return 2
    exe, work = os.path.abspath(args[0]), os.path.abspath(args[1])
    opts = {"payments": 20, "report": None, "to_cap": False, "batch": 1}
    i = 2
    while i < len(args):
        if args[i] == "--payments":
            opts["payments"] = int(args[i + 1])
            i += 2
        elif args[i] == "--report":
            opts["report"] = args[i + 1]
            i += 2
        elif args[i] == "--batch":
            opts["batch"] = max(1, min(12, int(args[i + 1])))
            i += 2
        elif args[i] == "--to-cap":
            opts["to_cap"] = True
            i += 1
        else:
            print("unknown argument %s" % args[i])
            return 2
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    procs = []
    try:
        run(exe, work, logs, procs, opts)
    finally:
        kill_all(procs)
    return check.result("resource_pay", logs)


def run(exe, work, logs, procs, opts):
    hdir = os.path.join(work, "host")
    hc = Proc("host", [exe, "--data-dir", hdir, "--role", "host", "--listen", "127.0.0.1:0", "--name", "hostres",
                       "--no-chain", "--no-interface", "--test-commands", "--test-pay-live"], logs, stdin=True)
    procs.append(hc)
    hkey = hc.wait_for(r"host key=([0-9a-f]{66})").group(1)
    port = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)").group(1)

    def member_proc(name):
        folder = name.split("-")[0]
        p = Proc(name, [exe, "--data-dir", os.path.join(work, folder), "--role", "member", "--name", folder,
                        "--no-chain", "--no-interface", "--test-commands", "--test-pay-live", "--reconnect-ms", "100",
                        "--connect", "%s@127.0.0.1:%s" % (hkey, port)], logs, stdin=True)
        procs.append(p)
        check(p.wait_for(r"connected peer=%s" % peer_id(hkey), timeout=20) is not None, "%s connects" % name)
        return p

    ma, mb = member_proc("a"), member_proc("b")

    def keys(p, role, scope, index, c):
        mark = p.mark()
        p.send(cmd(C.CH_KEYS, (12, scope), (14, index), (16, c)))
        m = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark)
        return C.fields(m.group(1)) if m else None

    def bp(k):
        return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

    def open_channel(mp, name, scope, c):
        index, cc = struct.pack(">I", 3), struct.pack(">I", c)
        hk, mk = keys(hc, "host", scope, index, cc), keys(mp, "member", scope, index, cc)
        mkey = mp.wait_for(r"member key=([0-9a-f]{66})").group(1)
        mm = mp.mark()
        mp.send(cmd(C.SET_CONDITIONS, (12, struct.pack(">BHQIIIHBB", 0, 0, 0, C.FEE_CAP, 0, 0, 0, 0, 0)),
                    (14, struct.pack(">I", 0))))
        check(mp.wait_for(r"command-result .*status=200", start=mm, timeout=10) is not None,
              "%s saves conditions with a fee cap" % name)
        mm, hm = mp.mark(), hc.mark()
        mp.send(cmd(C.CH_OPEN, (12, bytes.fromhex(hkey)), (14, scope), (16, index), (18, cc),
                    (20, bytes.fromhex(hk["factory"])), (22, bp(hk)), (30, u64(FUND))))
        mo = mp.wait_for(r"node-log chan-opened channel=(\w+) role=member", start=mm)
        hc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(mkey)), (14, scope), (16, index), (18, cc),
                    (20, bytes.fromhex(mk["factory"])), (22, bp(mk)), (24, bytes.fromhex(mk["K"])),
                    (26, bytes.fromhex(mk["payout"])), (30, u64(FUND))))
        if not mo:
            check(False, "%s's channel opens" % name)
            return None
        chan = mo.group(1)
        ok = hc.wait_for(r"node-log chan-own channel=%s n=0" % chan, start=hm, timeout=20) is not None and \
            mp.wait_for(r"node-log chan-signed-other channel=%s n=0" % chan, start=mm, timeout=20) is not None
        check(ok, "%s's channel: commitment 0 on both sides" % name)
        return chan

    scope = bytes([0x52]) * 32
    ca, cb = open_channel(ma, "a", scope, 7), open_channel(mb, "b", scope, 8)
    if not (ca and cb):
        return

    polls = {"a": 0, "h": 0, "b": 0}

    def balance(p, chan):
        polls[p.name[0]] += 1                  # the test's own status calls, subtracted below
        mark = p.mark()
        p.send(cmd(C.CH_STATUS, (12, bytes.fromhex(chan))))
        m = p.wait_for(r"node-log (chan-status .*)", start=mark)
        C.wait_results(p, mark, 1)
        return int(C.fields(m.group(1)).get("member_balance", -1)) if m else -1

    def call(p, code, *a):
        mark = p.mark()
        p.send(cmd(code, *a))
        r = C.wait_results(p, mark, 1)
        r = r[0] if r else None
        why = None
        if r is None or r[0] not in (201, 202):
            m = p.wait_for(r"node-log pay-refused reason=(\w+)", start=mark, timeout=1)
            why = m.group(1) if m else None
        return r, why

    def all_four():
        return balance(ma, ca), balance(hc, ca), balance(mb, cb), balance(hc, cb)

    def restart_a(name):
        """Member A stopped and started again: (process, seconds to resume its channel, peak memory)."""
        ma.stop()
        t1 = time.time()
        p = member_proc(name)
        ok = p.wait_for(r"node-log chan-resumed channel=%s " % ca, timeout=120) is not None
        check(ok, "%s resumes its channel" % name)
        return p, time.time() - t1, proc_stats(p).get("VmHWM", 0)

    def batch(k, n0):
        """k payments at once (payments n0 .. n0+k-1, alternating A to B and B
        to A): every invoice, then every send, then wait until both members'
        balances show every payment sent. (made, refusal)."""
        ends = ((ma, ca), (mb, cb))
        invs, made, why = [], [], None
        for i in range(k):
            s = (n0 + i) % 2                     # 0: A pays B; 1: B pays A
            dst = ends[1 - s][0]
            im = dst.mark()
            r, w = call(dst, C.PAY_INVOICE, (12, u64(AMOUNT)), (14, u64(3600)))
            if r is None or r[0] != 201:
                why = "invoice %s %s" % (r, w)
                break
            dec = dst.wait_for(r"node-log pay-test-invoice decoded=([0-9a-f]{342})", start=im, timeout=5)
            if not dec:
                why = "no decoded invoice"
                break
            invs.append((s, bytes.fromhex(dec.group(1))))
        for s, inv in invs:
            src = ends[s][0]
            r, w = call(src, C.PAY_SEND, (12, inv), (14, u64(10000)), (16, u64(AMOUNT)), (18, u64(AMOUNT + 10)))
            if r is None or r[0] != 202:
                why = why or "send %s %s" % (r, w)
                break
            made.append(s)
        want = [bal[0], bal[1]]
        for s in made:
            want[s] -= AMOUNT
            want[1 - s] += AMOUNT
        end = time.time() + 60
        while time.time() < end:
            if balance(ma, ca) == want[0] and balance(mb, cb) == want[1]:
                break
            time.sleep(0.02)
        else:
            why = why or "not settled in 60 s"
        return made, want, why

    progs = (("a", ma, os.path.join(work, "a")), ("host", hc, hdir), ("b", mb, os.path.join(work, "b")))
    check(all_four() == (FUND, FUND, FUND, FUND), "both members hold %d sat, both ends agree" % FUND)
    # the start before any payment: the base of the start-up model below
    ma, start0_s, start0_hwm = restart_a("a-start0")
    j0 = folder_bytes(os.path.join(work, "a"))[1]
    progs = (("a", ma, os.path.join(work, "a")), progs[1], progs[2])
    # What one of the test's own status calls costs each program (its log
    # lines are writes too): measured here and subtracted from the payments'.
    cal0 = {n: proc_stats(p) for n, p, _ in progs}
    for _ in range(CAL_POLLS):
        balance(ma, ca), balance(hc, ca), balance(mb, cb)
    cal1 = {n: proc_stats(p) for n, p, _ in progs}
    per_poll = {n: {k: (cal1[n].get(k, 0) - cal0[n].get(k, 0)) / CAL_POLLS for k in ("wchar", "syscw", "cpu")}
                for n, _, _ in progs}
    for k in polls:
        polls[k] = 0
    recv = [0, 0]               # payments each member received (a, b)
    first = {n: sample(p, d) for n, p, d in progs}
    marks = {n: p.mark() for n, p, _ in progs}
    t0 = time.time()
    bal = [FUND, FUND]          # a, b
    done, refused, n_target, k = 0, None, opts["payments"], opts["batch"]
    while opts["to_cap"] or done < n_target:
        n = k if opts["to_cap"] else min(k, n_target - done)
        made, want, why = batch(n, done)
        bal = want
        done += len(made)
        for x in made:
            recv[1 - x] += 1
        if why:
            refused = why
            break
        if done % CHECK_EVERY < n:
            got = all_four()
            if got != (bal[0], bal[0], bal[1], bal[1]):
                check(False, "after %d payments all four ends hold %s (got %s)" % (done, bal, got))
                return
    elapsed = time.time() - t0
    last = {n: sample(p, d) for n, p, d in progs}
    used = dict(polls)          # the status calls made while paying
    got = all_four()
    check(got == (bal[0], bal[0], bal[1], bal[1]),
          "after %d payments all four ends agree to the sat: a %d, b %d (%s)" % (done, bal[0], bal[1], got))
    if not opts["to_cap"]:
        check(refused is None and done == n_target, "%d of %d payments made (%s)" % (done, n_target, refused))
    if done == 0:
        return

    # revocations and penalties a member took, from its own log
    def revoked(p, mark):
        n = pen = 0
        for line in p.lines[mark:]:
            if "node-log chan-revoked " in line:
                n += 1
                f = C.fields(line.split("node-log ", 1)[1])
                pen += int(f.get("penalties", 0))
        return n, pen

    rev = {n: revoked(p, marks[n]) for n, p, _ in progs if n != "host"}

    # A start reads the whole journal (ports/storage/journal.c read_device, then a
    # decryption buffer of the same size): member A restarts again, and its peak
    # memory and time to resume are set against those of the start before any
    # payment (start0): start time = start0 + slope x journal growth.
    a_journal = last["a"]["journal"]
    ran = progs
    ma, start_s, restart_hwm = restart_a("a-restarted")
    check(balance(ma, ca) == bal[0], "after its restart member A still holds %d sat" % bal[0])
    start_slope = max(0.0, (start_s - start0_s) / max(1, a_journal - j0))
    progs = (("a", ma, os.path.join(work, "a")), progs[1], progs[2])
    per = {}
    for n, _, _ in progs:
        a, b = first[n], last[n]
        own = used[n[0]]
        pp = per_poll[n]

        def net(k):
            return max(0.0, (b.get(k, 0) - a.get(k, 0)) - own * pp[k]) / done
        per[n] = {
            "folder": (b["folder"] - a["folder"]) / done,
            "journal": (b["journal"] - a["journal"]) / done,
            "wchar": net("wchar"),
            "syscw": net("syscw"),
            "cpu_ms": 1000.0 * net("cpu"),
            "hwm": b.get("VmHWM", 0),
            "base_folder": a["folder"],
            "base_journal": a["journal"],
        }
    rev_pp = max(rev[m][0] for m in rev) / done
    pen_pp = max(rev[m][1] for m in rev) / done
    mem = max((per["a"], per["b"]), key=lambda x: x["folder"])
    host = per["host"]

    lines = ["# resource_pay: %d payments of %d sat in %.1f s (%.0f ms each, wall)" %
             (done, AMOUNT, elapsed, 1000.0 * elapsed / done), ""]
    lines.append("| Per payment | member (worse of A, B) | host (2 channels) |")
    lines.append("|---|---|---|")
    for key, what in (("folder", "data folder bytes"), ("journal", "journal bytes"), ("wchar", "bytes written"),
                      ("syscw", "write calls"), ("cpu_ms", "processor ms")):
        lines.append("| %s | %.0f | %.0f |" % (what, mem[key], host[key]))
    lines.append("| peak resident memory (MiB) | %.1f | %.1f |" % (max(per["a"]["hwm"], per["b"]["hwm"]) / MiB,
                                                                  host["hwm"] / MiB))
    lines.append("| host revocations taken, penalties | %.2f, %.2f | |" % (rev_pp, pen_pp))
    lines.append("| member A started: journal, peak memory, time to resume, before and after | "
                 "%.1f / %.1f MiB, %.1f / %.1f MiB, %.2f / %.2f s | |" %
                 (j0 / MiB, a_journal / MiB, start0_hwm / MiB, restart_hwm / MiB, start0_s, start_s))
    lines.append("")

    # projections: P payments per member; the host routes n.P/2
    def member_at(P):
        return {"folder": mem["base_folder"] + mem["folder"] * P, "journal": mem["base_journal"] + mem["journal"] * P,
                "written": mem["wchar"] * P, "cpu_s": mem["cpu_ms"] * P / 1000.0}

    def host_at(n, P):
        routed = n * P / 2.0
        return {"folder": host["base_folder"] + host["folder"] * routed,
                "journal": host["base_journal"] + host["journal"] * routed,
                "written": host["wchar"] * routed, "cpu_s": host["cpu_ms"] * routed / 1000.0, "routed": routed}

    lines.append("| Members | Payments each | member folder | member journal | host routed | host folder | "
                 "host written | host cpu |")
    lines.append("|---|---|---|---|---|---|---|---|")
    for P in PAYMENTS:
        m = member_at(P)
        for n in MEMBERS:
            h = host_at(n, P)
            lines.append("| %d | %d | %.0f MiB | %.0f MiB | %d | %.0f MiB | %.1f GiB | %.0f s |" %
                         (n, P, m["folder"] / MiB, m["journal"] / MiB, h["routed"], h["folder"] / MiB,
                          h["written"] / GiB, h["cpu_s"]))
    cap_pay = int(min(CHW_MAX_ENTRIES / rev_pp if rev_pp else 1e18, CHW_MAX_PEN / pen_pp if pen_pp else 1e18))
    jr_pay = int((JOURNAL_HARD - mem["base_journal"]) / mem["journal"]) if mem["journal"] else 10 ** 9
    js_pay = int((JOURNAL_SOFT - mem["base_journal"]) / mem["journal"]) if mem["journal"] else 10 ** 9
    lines.append("")
    lines.append("A member's channel: penalty file full after about %d payments; its journal reaches the soft "
                 "limit after about %d and the hard limit (the node stops) after about %d." % (cap_pay, js_pay, jr_pay))
    lines.append("Tower upload per payment: %.0f bytes (%.2f revocations x (state blob %d + backup blob >= %d))." %
                 (rev_pp * (STATE_BLOB + BACKUP_BLOB_MIN), rev_pp, STATE_BLOB, BACKUP_BLOB_MIN))

    # the limits: measured value, and whether it passes
    values = {
        "LM-1": max(per["a"]["hwm"], per["b"]["hwm"]),
        "LM-2": None,   # projected: the host holds 4 channels today (GZ_NODE_MAX_CHANNELS)
        "LD-1": member_at(10000)["folder"],
        "LD-2": member_at(10000)["journal"],
        "LD-3": host_at(64, 1000)["journal"],
        "LW-1": mem["wchar"],
        "LW-2": mem["syscw"],
        "LT-1": mem["cpu_ms"],
        "LT-2": host["cpu_ms"],
        "LM-1s": restart_hwm + 2 * max(0.0, member_at(10000)["journal"] - a_journal),
        "LT-3": start0_s + start_slope * max(0.0, member_at(10000)["journal"] - j0),
        "LP-1": None,   # lower is worse: checked below
        "LR-1": rev_pp * (STATE_BLOB + BACKUP_BLOB_MIN),
    }
    sanitized = os.environ.get("GZ_RESOURCE_SANITIZED") == "1"
    lines.append("")
    lines.append("| Limit | What | Bound | Value | Result |")
    lines.append("|---|---|---|---|---|")
    for name, (what, bound) in LIMITS.items():
        v = values[name]
        if name == "LP-1":
            v, over = cap_pay, cap_pay < bound
        elif v is None:
            lines.append("| %s | %s | %s | — | projected (waits for 64-member factories) |" % (name, what, bound))
            continue
        else:
            over = v > bound
        # memory and time are not measured under sanitizers (their own overhead), only reported
        if name == "LT-3" and a_journal - j0 < 64 * MiB:
            lines.append("| %s | %s | %s | %.0f | reported: the journal grew %.1f MiB, too little to project a start "
                         "from (checked by the long run) |" % (name, what, bound, v, (a_journal - j0) / MiB))
            continue
        timing = name.startswith(("LM", "LT"))
        if timing and sanitized:
            lines.append("| %s | %s | %s | %.0f | not checked (sanitizer build) |" % (name, what, bound, v))
            continue
        if name in KNOWN_OVER:
            res = "known over: %s" % KNOWN_OVER[name] if over else "NOW MET: move it out of KNOWN_OVER"
            check(over, "%s (%s) is still over, as KNOWN_OVER says (%.0f against %s); if a fix met it, move it "
                  "to the checked limits in this file and in 05-member-cap.md 11.4" % (name, what, v, bound))
        else:
            res = "over" if over else "within"
            check(not over, "%s: %s = %.0f, within %s" % (name, what, v, bound))
        lines.append("| %s | %s | %s | %.0f | %s |" % (name, what, bound, v, res))

    # the code facts the projection rests on, cross-checked against the measurement
    check(rev_pp > 0, "each payment revokes host states at the members (%.2f a payment)" % rev_pp)
    check(cap_pay <= CHW_MAX_ENTRIES, "the penalty file fills before %d payments (%d)" % (CHW_MAX_ENTRIES, cap_pay))

    if opts["to_cap"] and refused is not None and "node_busy" in refused and "invoice" in refused:
        # Today the run stops first at LP-2: a member keeps GZ_PAY_MAX_INV
        # invoices and never frees a paid one, so its 17th invoice is refused.
        # Asserted exactly; once LP-2 is fixed the run goes on to the penalty file.
        check(max(recv) == GZ_PAY_MAX_INV,
              "LP-2 (known over): the run stopped at a member's invoice cap: %d received, the next invoice "
              "refused 503 node_busy (%s)" % (max(recv), refused))
        lines.append("")
        lines.append("Long run: stopped at the invoice cap (LP-2, known over) after %d payments (%d and %d "
                     "received); the penalty-file cap (LP-1, %d payments projected) waits for LP-2's fix." %
                     (done, recv[0], recv[1], cap_pay))
    elif opts["to_cap"]:
        # The long run: paid until the member's penalty file was full. The
        # refusal must be the fail-closed one (409 not_live, chan-watch-full),
        # near the projected count, with every sat where it was.
        check(refused is not None, "the run reached the penalty-file cap (stopped after %d payments)" % done)
        full = any(p.find(r"node-log chan-watch-full ", start=marks[n])[0] is not None for n, p, _ in ran)
        check(full, "the stop is the member's full penalty file (chan-watch-full), not another failure (%s)" % refused)
        check(refused is not None and "not_live" in refused,
              "the payment past the cap is refused 409 not_live before anything leaves (%s)" % refused)
        check(abs(done - cap_pay) <= max(4, cap_pay // 50),
              "the cap came where projected: %d payments made, %d projected" % (done, cap_pay))
        lines.append("")
        lines.append("Long run: payments stopped after %d (projected %d): %s." % (done, cap_pay, refused))
    else:
        # LP-2 (known over): a paid invoice's slot is never freed. Member B has
        # been paid recv[1] times; it can issue exactly GZ_PAY_MAX_INV - recv[1]
        # more invoices, and the next is refused 503 node_busy.
        opened, r = 0, None
        for _ in range(GZ_PAY_MAX_INV + 1):
            r, _w = call(mb, C.PAY_INVOICE, (12, u64(AMOUNT)), (14, u64(3600)))
            if r is None or r[0] != 201:
                break
            opened += 1
        check(opened == GZ_PAY_MAX_INV - recv[1] and r is not None and r[0] == 503 and "node_busy" in str(r),
              "LP-2 (known over): member B, paid %d times, issues %d more invoices and the next is refused 503 "
              "node_busy (%d issued, %s): paid invoices keep their slots" % (recv[1], GZ_PAY_MAX_INV - recv[1],
                                                                            opened, r))
        lines.append("")
        lines.append("| LP-2 | payments a member can receive | 10000 | %d | known over: a paid invoice's slot is never "
                     "freed (core/payment/pay_payee.c reuses only unused or expired unpaid slots) |" % GZ_PAY_MAX_INV)
    for _, p, _ in ran + (progs[0],):
        check(p.count(r"node-error") == 0, "%s: no node-error line" % p.name)
    text = "\n".join(lines) + "\n"
    print(text)
    if opts["report"]:
        with open(opts["report"], "w") as f:
            f.write(text)


if __name__ == "__main__":
    sys.exit(main())
