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
       resource_pay.py --self-test
  --batch K payments in flight at once (1 to 12, the channel's limit each way;
            default 1): the long run uses it to reach the cap in its budget
  --to-cap  (the long run, deep checks) measure the first N payments, project
            which cap binds first (first_cap: the invoice slots while LP-2
            stands, the host's journal, the member's journal, the penalty
            file), pay to 90 % of it and restart member A there (the start-up
            figures, LT-3 and LM-1s, on a large journal), then pay on until the
            programs refuse, and assert that the projected cap stopped them,
            fail closed, near the projected count, with every sat accounted for.
  --self-test the evaluation alone, on the figures recorded below (no
            programs): the recorded run passes; a run whose per-payment journal,
            folder or write figures are 1.5 times the recorded ones fails; the
            projected first cap is the one expected (ctest program_resource_ratchet).

Ratchets (rev300a H1): every limit in KNOWN_OVER has a ratchet in RATCHET, the
value recorded on the code of the day plus about 10 % (minus, where lower is
worse). Above it the test fails: "worse than recorded". Find the cause, or
raise the ratchet in the same PR and say why in that PR and in RATCHET_WHY.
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
    "LM-1s": ("member program, peak memory at a start after 10,000 payments (the journal read once, plus an 8 MiB "
              "entry buffer; projected no further than the hard limit)", 256 * MiB),
    "LM-2": ("host program, peak resident memory at 64 members", 1 * GiB),
    "LD-1": ("member data folder after 10,000 payments", 512 * MiB),
    "LD-2": ("member journal stays below the soft limit for 10,000 payments", JOURNAL_SOFT),
    "LD-3": ("host journal stays below the soft limit, 64 members x 1,000 payments", JOURNAL_SOFT),
    "LW-1": ("member bytes written per payment (wchar: files, log and sockets together; disk wear)", 512 * 1024),
    "LW-2": ("member write calls per payment", 200),
    "LT-1": ("member processor time per payment, ms", 100),
    "LT-2": ("host processor time per routed payment, ms", 100),
    "LT-3": ("member start (channel resumed) after 10,000 payments, s", 60),
    "LP-1": ("payments a member's channel carries before its penalty file is full", 10000),
    "LR-1": ("tower bytes a member uploads per payment", 64 * 1024),
    "LP-2": ("payments a member can receive", 10000),
}
LOWER_IS_WORSE = ("LP-1", "LP-2")
TIMING = ("LT-1", "LT-2", "LT-3")       # checked on a Release build only, never sanitized (rev300a M3)
MEMORY = ("LM-1", "LM-1s")              # not checked under sanitizers (their own overhead)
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
             "read_device reads the file whole once; the entry buffer is at most GZ_JOURNAL_ENTRY_MAX, 8 MiB)",
    "LW-1": "the payment record saved whole with every batch: 129,272 bytes since #285 (65,528 before, when a "
            "member wrote 357 KB a payment); per-record saves or compaction",
    "LP-1": "penalty-file compaction or a larger file (channel_watch.h GZ_CHW_MAX_ENTRIES 4,096): "
            "the member's channel stops taking payments when it is full",
    "LP-2": "job invslots: a paid invoice's slot is never freed (core/payment/pay_payee.c reuses only unused or "
            "expired unpaid slots), so a member receives GZ_PAY_MAX_INV payments and no more",
}


# ---- the ratchets (rev300a H1, D-300-1): the value recorded plus about 10 % ----
# A known-over limit worse than its ratchet fails the test. Raise one only in a
# PR that says why, and write the reason here.
RATCHET = {
    "LD-1": 6_720_000_000,    # recorded 6,106,600,507 B: member folder at 10,000 payments
    "LD-2": 6_720_000_000,    # recorded 6,103,239,444 B: member journal at 10,000 payments
    "LD-3": 57_200_000_000,   # recorded 51,986,165,655 B: host journal at 64 x 1,000 (1,624,548 B a routed payment)
    "LM-1s": 1_260_000_000,   # recorded about 1,142,000,000 B: one journal at the hard limit, 8 MiB, the program
    "LW-1": 673_000,          # recorded 611,986 B written a payment
    "LP-1": 1_843,            # floor: recorded 2,048 payments (2 revocations a payment; about 2,520 six in flight)
    "LP-2": GZ_PAY_MAX_INV,   # floor, exact: 16 invoice slots, a paid one never freed
}
RATCHET_WHY = "recorded 2026-12-17 on main after #285 (Release, 20 payments one at a time), plus about 10 %"

# What the run recorded then (Release, 20 payments, one at a time, the code of
# main after #285): the self-test's base. Per payment ("routed" for the host).
RECORDED = {
    "mem": {"folder": 610645, "journal": 610309, "wchar": 611986, "syscw": 31, "cpu_ms": 38,
            "base_folder": 150507, "base_journal": 149444},
    "host": {"folder": 1625164, "journal": 1624548, "wchar": 1628839, "syscw": 49, "cpu_ms": 68,
             "base_folder": 630271, "base_journal": 629655},
    "hwm": 81346560, "restart_hwm": 80635494, "a_journal": 12373197, "j0": 149444,
    "start0_s": 0.19, "start_slope": 0.51 / 12223753, "rev_pp": 2.0, "pen_pp": 2.0, "inv_cap": GZ_PAY_MAX_INV,
}


def member_at(m, P):
    mem = m["mem"]
    return {"folder": mem["base_folder"] + mem["folder"] * P, "journal": mem["base_journal"] + mem["journal"] * P,
            "written": mem["wchar"] * P, "cpu_s": mem["cpu_ms"] * P / 1000.0}


def host_at(m, n, P):
    """The host when each of n members makes P payments: it routes n.P/2."""
    h = m["host"]
    routed = n * P / 2.0
    return {"folder": h["base_folder"] + h["folder"] * routed, "journal": h["base_journal"] + h["journal"] * routed,
            "written": h["wchar"] * routed, "cpu_s": h["cpu_ms"] * routed / 1000.0, "routed": routed}


def caps(m):
    """Payments this run's pattern (two members, every payment through the
    host, alternating) can make before each cap: {kind: payments}."""
    mem, h = m["mem"], m["host"]
    big = 10 ** 9
    out = {
        "penalty": int(min(CHW_MAX_ENTRIES / m["rev_pp"] if m["rev_pp"] else big,
                           CHW_MAX_PEN / m["pen_pp"] if m["pen_pp"] else big)),
        "member-journal": int((JOURNAL_HARD - mem["base_journal"]) / mem["journal"]) if mem["journal"] else big,
        "host-journal": int((JOURNAL_HARD - h["base_journal"]) / h["journal"]) if h["journal"] else big,
    }
    if "LP-2" in KNOWN_OVER:
        # each member receives every other payment and GZ_PAY_MAX_INV in all
        out["invoice"] = 2 * GZ_PAY_MAX_INV
    return out


def first_cap(m):
    """(kind, payments) of the cap the run meets first (rev300a M1)."""
    c = caps(m)
    kind = min(c, key=lambda k: c[k])
    return kind, c[kind]


def figures(m):
    """The value of each limit, from the measured figures m."""
    j10k = member_at(m, 10000)["journal"]
    capped = min(j10k, JOURNAL_HARD)       # a journal past the hard limit cannot exist (rev300a M2)
    return {
        "LM-1": m["hwm"],
        "LM-2": None,   # projected: the host holds 4 channels today (GZ_NODE_MAX_CHANNELS)
        "LD-1": member_at(m, 10000)["folder"],
        "LD-2": j10k,
        "LD-3": host_at(m, 64, 1000)["journal"],
        "LW-1": m["mem"]["wchar"],
        "LW-2": m["mem"]["syscw"],
        "LT-1": m["mem"]["cpu_ms"],
        "LT-2": m["host"]["cpu_ms"],
        # a start holds the journal once (read_device) plus an entry buffer of
        # at most 8 MiB: the measured start's peak, plus the journal still to come
        "LM-1s": m["restart_hwm"] + max(0.0, capped - m["a_journal"]),
        "LT-3": m["start0_s"] + m["start_slope"] * max(0.0, capped - m["j0"]),
        "LP-1": caps(m)["penalty"],
        "LR-1": m["rev_pp"] * (STATE_BLOB + BACKUP_BLOB_MIN),
        "LP-2": m.get("inv_cap"),
    }


def evaluate(m, release, sanitized, batched=False):
    """Every limit: [(name, what, bound, value, result, ok)]. ok False fails the test.
    The limits are defined for payments made one at a time; with several in
    flight (batched) a commitment carries several payments and the figures a
    payment are lower, so a known-over limit met there is reported, not
    failed (the ratchets still apply)."""
    v_all = figures(m)
    rows = []
    for name, (what, bound) in LIMITS.items():
        v = v_all[name]
        lower = name in LOWER_IS_WORSE
        if v is None:
            rows.append((name, what, bound, None, "projected (waits for 64-member factories)"
                         if name == "LM-2" else "not measured in this run", True))
            continue
        if name == "LT-3" and m["a_journal"] - m["j0"] < 64 * MiB:
            rows.append((name, what, bound, v, "reported: the journal grew %.1f MiB, too little to project a start "
                         "from" % ((m["a_journal"] - m["j0"]) / MiB), True))
            continue
        if name in TIMING and (sanitized or not release):
            rows.append((name, what, bound, v, "not checked (processor time: Release builds only)", True))
            continue
        if name in MEMORY and sanitized:
            rows.append((name, what, bound, v, "not checked (sanitizer build)", True))
            continue
        over = v < bound if lower else v > bound
        if name in KNOWN_OVER:
            r = RATCHET.get(name)
            worse = r is not None and (v < r if lower else v > r)
            if not over and batched:
                rows.append((name, what, bound, v, "met with payments in flight (the limit is defined one payment "
                             "at a time; reported)", True))
            elif not over:
                rows.append((name, what, bound, v, "NOW MET: move it out of KNOWN_OVER and RATCHET, here and in "
                             "05-member-cap.md 11.4", False))
            elif worse:
                rows.append((name, what, bound, v, "WORSE THAN RECORDED: ratchet %s (%s); find the cause, or raise "
                             "the ratchet in the same PR with the reason" % (r, "floor" if lower else "ceiling"), False))
            else:
                rows.append((name, what, bound, v, "known over (ratchet %s): %s" % (r, KNOWN_OVER[name]), True))
        else:
            rows.append((name, what, bound, v, "over" if over else "within", not over))
    return rows


def scaled(m, factor, keys=("folder", "journal", "wchar")):
    """m with the per-payment figures `keys` of the member and host times `factor`."""
    out = dict(m)
    out["mem"] = dict(m["mem"])
    out["host"] = dict(m["host"])
    for k in keys:
        out["mem"][k] *= factor
        out["host"][k] *= factor
    return out


def self_test():
    """The evaluation on recorded figures (ctest program_resource_ratchet)."""
    def failed(m, release=True, sanitized=False):
        return sorted(r[0] for r in evaluate(m, release, sanitized) if not r[5])

    check(failed(RECORDED) == [], "the recorded run passes every limit and ratchet (%s)" % failed(RECORDED))
    for name in KNOWN_OVER:
        check(name in RATCHET, "known-over %s has a ratchet" % name)
    for keys, must in ((("journal",), {"LD-2", "LD-3"}), (("folder",), {"LD-1"}), (("wchar",), {"LW-1"})):
        got = set(failed(scaled(RECORDED, 1.5, keys)))
        check(must <= got, "per-payment %s x 1.5 fails %s (failed: %s)" % ("/".join(keys), sorted(must), sorted(got)))
    worse = dict(RECORDED, rev_pp=RECORDED["rev_pp"] * 1.5)
    check("LP-1" in failed(worse), "1.5 times the revocations a payment fails LP-1's floor (%s)" % failed(worse))
    worse = dict(RECORDED, inv_cap=GZ_PAY_MAX_INV - 1)
    check("LP-2" in failed(worse), "one invoice slot fewer fails LP-2's floor (%s)" % failed(worse))
    # a known-over limit met is reported, so the entry moves out
    met = scaled(RECORDED, 0.01, ("folder",))
    check("LD-1" in failed(met), "LD-1 met (the folder a hundredth) fails until moved out of KNOWN_OVER")
    lw = dict(RECORDED, mem=dict(RECORDED["mem"], wchar=518237))   # the long run's figure, six in flight
    check("LW-1" not in [r[0] for r in evaluate(lw, True, False, batched=True) if not r[5]],
          "LW-1 met with six payments in flight is reported, not failed (the limit is one payment at a time)")
    check("LW-1" in failed(lw), "LW-1 met one payment at a time fails until moved out of KNOWN_OVER")
    lw = dict(RECORDED, mem=dict(RECORDED["mem"], wchar=RECORDED["mem"]["wchar"] * 1.5))
    check("LW-1" in [r[0] for r in evaluate(lw, True, False, batched=True) if not r[5]],
          "the ratchets still apply with payments in flight")
    # processor time: checked on Release only, never sanitized (M3)
    slow = dict(RECORDED, mem=dict(RECORDED["mem"], cpu_ms=500))
    check("LT-1" in failed(slow), "500 ms a payment fails LT-1 on Release")
    check("LT-1" not in failed(slow, release=False), "processor time is not checked on a Debug build")
    check("LT-1" not in failed(slow, sanitized=True), "processor time is not checked on a sanitizer build")
    # start-up memory: one copy of the journal, never past the hard limit (M2)
    lm1s = figures(RECORDED)["LM-1s"]
    check(lm1s <= RECORDED["restart_hwm"] + JOURNAL_HARD,
          "LM-1s projects one copy of the journal, at most the hard limit (%.0f MiB)" % (lm1s / MiB))
    # the first cap by projection (M1): the invoice slots while LP-2 stands, then the host's journal
    kind, n = first_cap(RECORDED)
    check((kind, n) == ("invoice", 2 * GZ_PAY_MAX_INV), "the run stops first at the invoice slots (%s %d)" % (kind, n))
    saved = KNOWN_OVER.pop("LP-2")
    try:
        kind, n = first_cap(RECORDED)
        check(kind == "host-journal" and 600 <= n <= 700,
              "after LP-2's fix, the host's journal binds first, at about 660 payments (%s %d)" % (kind, n))
        c = caps(RECORDED)
        check(c["host-journal"] < c["member-journal"] < c["penalty"],
              "the journals bind before the penalty file (%s)" % c)
    finally:
        KNOWN_OVER["LP-2"] = saved
    return check.result("resource_pay --self-test", "(no programs)")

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
    if args == ["--self-test"]:
        return self_test()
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

    def balance(p, chan, timeout=60):
        polls[p.name[0]] += 1                  # the test's own status calls, subtracted below
        mark = p.mark()
        p.send(cmd(C.CH_STATUS, (12, bytes.fromhex(chan))))
        m = p.wait_for(r"node-log (chan-status .*)", start=mark, timeout=timeout)
        C.wait_results(p, mark, 1, timeout=min(20, timeout))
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

    def batch(k, n0, bal):
        """k payments at once (payments n0 .. n0+k-1, alternating A to B and B
        to A): every invoice, then every send, then wait until both members'
        balances show every payment sent. (made, balances if all settled, refusal)."""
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
            if balance(ma, ca, 10) == want[0] and balance(mb, cb, 10) == want[1]:
                break
            time.sleep(0.02)
        else:
            why = why or "not settled in 60 s"
        return made, want, why

    def pay(target, k, done, bal):
        """Pays until `done` reaches `target` (None: until the programs refuse).
        (done, balances before the last batch, balances had it all settled, refusal)."""
        while target is None or done < target:
            n = k if target is None else min(k, target - done)
            made, want, why = batch(n, done, bal)
            for x in made:
                recv[1 - x] += 1
            done += len(made)
            if why:
                return done, bal, want, why
            bal = want
            if done % CHECK_EVERY < n:
                got = all_four()
                if got != (bal[0], bal[0], bal[1], bal[1]):
                    return done, bal, bal, "after %d payments the ends disagree: %s, want %s" % (done, got, bal)
        return done, bal, bal, None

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
    k = opts["batch"]

    # Phase 1: the measured payments (the per-payment figures come from these alone).
    done, bal, _, refused = pay(opts["payments"], k, 0, [FUND, FUND])
    done1 = done
    elapsed = time.time() - t0
    mid = {n: sample(p, d) for n, p, d in progs}
    ends1 = {n: p.mark() for n, p, _ in progs}
    used = dict(polls)          # the status calls made while paying
    check(refused is None and done == opts["payments"],
          "%d of %d measured payments made (%s)" % (done, opts["payments"], refused))
    if done == 0:
        return

    # revocations and penalties a member took, from its own log
    def revoked(p, mark, end):
        n = pen = 0
        for line in p.lines[mark:end]:
            if "node-log chan-revoked " in line:
                n += 1
                f = C.fields(line.split("node-log ", 1)[1])
                pen += int(f.get("penalties", 0))
        return n, pen

    rev = {n: revoked(p, marks[n], ends1[n]) for n, p, _ in progs if n != "host"}
    per = {}
    for n, _, _ in progs:
        a, b = first[n], mid[n]
        own = used[n[0]]
        pp = per_poll[n]

        def net(key):
            return max(0.0, (b.get(key, 0) - a.get(key, 0)) - own * pp[key]) / done1
        per[n] = {
            "folder": (b["folder"] - a["folder"]) / done1,
            "journal": (b["journal"] - a["journal"]) / done1,
            "wchar": net("wchar"),
            "syscw": net("syscw"),
            "cpu_ms": 1000.0 * net("cpu"),
            "hwm": b.get("VmHWM", 0),
            "base_folder": a["folder"],
            "base_journal": a["journal"],
        }
    mem = max((per["a"], per["b"]), key=lambda x: x["folder"])
    m = {"mem": mem, "host": per["host"], "hwm": max(per["a"]["hwm"], per["b"]["hwm"]),
         "rev_pp": max(rev[x][0] for x in rev) / done1, "pen_pp": max(rev[x][1] for x in rev) / done1,
         "j0": j0, "start0_s": start0_s, "inv_cap": None}
    ran = [p for _, p, _ in progs]          # every member A process too
    lines = []

    if not opts["to_cap"]:
        got = all_four()
        check(got == (bal[0], bal[0], bal[1], bal[1]),
              "after %d payments all four ends agree to the sat: a %d, b %d (%s)" % (done, bal[0], bal[1], got))
        a_journal = mid["a"]["journal"]
        ma, start_s, restart_hwm = restart_a("a-restarted")
        ran.append(ma)
        check(balance(ma, ca) == bal[0], "after its restart member A still holds %d sat" % bal[0])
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
        m["inv_cap"] = recv[1] + opened
    else:
        # The long run (rev300a M1): the first cap by projection from the
        # measured payments; pay to 90 % of it and measure a start there (the
        # host must be up for the member to resume); then on to the cap.
        kind, proj = first_cap(m)
        c = caps(m)
        lines.append("Long run: caps projected from the first %d payments: %s; the first: %s at %d." %
                     (done1, ", ".join("%s %d" % (x, c[x]) for x in sorted(c, key=c.get)), kind, proj))
        if refused is None:
            done, bal, _, refused = pay(max(done, proj * 9 // 10), k, done, bal)
        check(refused is None, "no refusal before 90 %% of the projected cap (%d of %d: %s)" % (done, proj, refused))
        a_journal = folder_bytes(os.path.join(work, "a"))[1]
        ma, start_s, restart_hwm = restart_a("a-near-cap")
        ran.append(ma)
        check(balance(ma, ca) == bal[0], "after its restart near the cap member A still holds %d sat" % bal[0])
        if refused is None:
            done, bal, want, refused = pay(None, k, done, bal)
        check(refused is not None, "the run reached a cap (stopped after %d payments)" % done)
        refused = refused or ""
        now = (("a", ma), ("host", hc), ("b", mb))
        broken = {n: p.find(r"fatal why=storage-failed")[0] is not None for n, p in now}
        if "invoice" in refused and "node_busy" in refused:
            got_kind = "invoice"
        elif any(p.find(r"node-log chan-watch-full ", start=marks.get(p.name, 0))[0] is not None for p in ran):
            got_kind = "penalty"
        elif broken["host"]:
            got_kind = "host-journal"
        elif broken["a"] or broken["b"]:
            got_kind = "member-journal"
        else:
            got_kind = "other: %s" % refused
        check(got_kind == kind, "the cap that stopped the run is the one projected: %s (projected %s)" % (got_kind, kind))
        if got_kind == "invoice":
            # Today: LP-2, each member received GZ_PAY_MAX_INV and its next invoice is refused.
            check(max(recv) == GZ_PAY_MAX_INV and done == proj,
                  "LP-2 (known over): stopped at a member's invoice slots after %d payments (projected %d): %d and "
                  "%d received, the next invoice refused 503 node_busy (%s)" % (done, proj, recv[0], recv[1], refused))
            m["inv_cap"] = max(recv)
        elif got_kind == "penalty":
            check("not_live" in refused, "the payment past the penalty file's cap is refused 409 not_live before "
                  "anything leaves (%s)" % refused)
            check(abs(done - proj) <= max(4, proj // 50), "the penalty file filled where projected: %d payments, "
                  "%d projected" % (done, proj))
        elif got_kind.endswith("journal"):
            who = ("host",) if got_kind == "host-journal" else ("a", "b")
            check(not any(broken[x] for x in broken if x not in who),
                  "only the program whose journal is full stopped (%s)" % broken)
            check(abs(done - proj) <= max(2 * k, proj * 3 // 100),
                  "the journal filled where projected: %d payments, %d projected" % (done, proj))
        if got_kind in ("invoice", "penalty"):
            got = all_four()
            check(got == (bal[0], bal[0], bal[1], bal[1]), "after the cap all four ends agree to the sat: a %d, "
                  "b %d (%s)" % (bal[0], bal[1], got))
        else:
            # The program with a full journal stopped (fatal why=storage-failed,
            # fail closed: nothing saved past the hard limit). On the live
            # members every sat is in a balance or in an HTLC of the last batch,
            # a whole number of payments (the HTLCs are claimable on chain).
            live = [(x, p, ch) for x, (p, ch) in enumerate(((ma, ca), (mb, cb))) if not broken["ab"[x]]]
            vals = {x: balance(p, ch, 10) for x, p, ch in live}
            for x, v in vals.items():
                d = v - bal[x]
                check(v >= 0 and d % AMOUNT == 0 and abs(d) <= k * AMOUNT,
                      "member %s holds %d sat: %d before the last batch, whole payments of it" % ("ab"[x], v, bal[x]))
            if len(vals) == 2:
                held = 2 * FUND - vals[0] - vals[1]
                check(0 <= held <= k * AMOUNT and held % AMOUNT == 0,
                      "both members' balances and the last batch's HTLCs make %d sat (%d in HTLCs)" % (2 * FUND, held))
        lines.append("Long run: stopped after %d payments at %s (projected %s at %d): %s." %
                     (done, got_kind, kind, proj, refused))

    m.update({"restart_hwm": restart_hwm, "a_journal": a_journal,
              "start_slope": max(0.0, (start_s - start0_s) / max(1, a_journal - j0))})
    host = m["host"]
    head = ["# resource_pay: %d measured payments of %d sat in %.1f s (%.0f ms each, wall), %d in flight; %d made "
            "in all" % (done1, AMOUNT, elapsed, 1000.0 * elapsed / done1, k, done), ""]
    head.append("| Per payment | member (worse of A, B) | host (2 channels) |")
    head.append("|---|---|---|")
    for key, what in (("folder", "data folder bytes"), ("journal", "journal bytes"),
                      ("wchar", "bytes written (wchar: files, log, sockets)"),
                      ("syscw", "write calls"), ("cpu_ms", "processor ms")):
        head.append("| %s | %.0f | %.0f |" % (what, mem[key], host[key]))
    head.append("| peak resident memory (MiB) | %.1f | %.1f |" % (m["hwm"] / MiB, host["hwm"] / MiB))
    head.append("| host revocations taken, penalties | %.2f, %.2f | |" % (m["rev_pp"], m["pen_pp"]))
    head.append("| member A started: journal, peak memory, time to resume, before and after | "
                "%.1f / %.1f MiB, %.1f / %.1f MiB, %.2f / %.2f s | |" %
                (j0 / MiB, a_journal / MiB, start0_hwm / MiB, restart_hwm / MiB, start0_s, start_s))
    head.append("")
    head.append("| Members | Payments each | member folder | member journal | host routed | host folder | "
                "host written | host cpu |")
    head.append("|---|---|---|---|---|---|---|---|")
    for P in PAYMENTS:
        mp = member_at(m, P)
        for n in MEMBERS:
            h = host_at(m, n, P)
            head.append("| %d | %d | %.0f MiB | %.0f MiB | %d | %.0f MiB | %.1f GiB | %.0f s |" %
                        (n, P, mp["folder"] / MiB, mp["journal"] / MiB, h["routed"], h["folder"] / MiB,
                         h["written"] / GiB, h["cpu_s"]))
    c = caps(m)
    head.append("")
    head.append("Caps for this run's pattern (payments): %s. The journals bind before the penalty file." %
                ", ".join("%s %d" % (x, c[x]) for x in sorted(c, key=c.get)))
    head.append("Tower upload per payment: %.0f bytes (%.2f revocations x (state blob %d + backup blob >= %d))." %
                (m["rev_pp"] * (STATE_BLOB + BACKUP_BLOB_MIN), m["rev_pp"], STATE_BLOB, BACKUP_BLOB_MIN))

    release = os.environ.get("GZ_RESOURCE_BUILD") == "Release"
    sanitized = os.environ.get("GZ_RESOURCE_SANITIZED") == "1"
    head.append("")
    head.append("| Limit | What | Bound | Value | Result |")
    head.append("|---|---|---|---|---|")
    for name, what, bound, v, res, ok in evaluate(m, release, sanitized, batched=k > 1):
        head.append("| %s | %s | %s | %s | %s |" % (name, what, bound, "—" if v is None else "%.0f" % v, res))
        check(ok, "%s (%s): %s, bound %s: %s" % (name, what, "—" if v is None else "%.0f" % v, bound, res))

    # the code facts the projection rests on, cross-checked against the measurement
    check(m["rev_pp"] > 0, "each payment revokes host states at the members (%.2f a payment)" % m["rev_pp"])
    check(c["penalty"] <= CHW_MAX_ENTRIES, "the penalty file fills before %d payments (%d)" % (CHW_MAX_ENTRIES,
                                                                                            c["penalty"]))
    for p in ran:
        if p.find(r"fatal why=storage-failed")[0] is None:
            check(p.count(r"node-error") == 0, "%s: no node-error line" % p.name)
    text = "\n".join(head + [""] + lines) + "\n"
    print(text)
    if opts["report"]:
        with open(opts["report"], "w") as f:
            f.write(text)

if __name__ == "__main__":
    sys.exit(main())
