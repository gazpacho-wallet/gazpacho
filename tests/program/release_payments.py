#!/usr/bin/env python3
"""A release build pays nothing over a factory's channel (docs/design-2026-12/SOLO-SWITCHES.md rows 23, 27, 28).

    python3 -I release_payments.py GAZPACHO GAZPACHO_TEST SOURCE_DIR CC INCLUDE_DIR...

Payments are opened by the zero-balance gate in a test build (core/node/chanpart.c, pay_opens). In the release
program every layer still refuses, each looked at where it is:
  1. the program's symbols: the host's own gate answer (gz_c_zb_credit_host) and the frozen fee's reader (gz_ct_fee)
     are in gazpacho-test and not in gazpacho;
  2. the channel part as the release compiler sees it: S-B (design2) and S-C (host_stop_credit) are each written once,
     with the value that pays nothing, and nothing names pay_open; the test build's text shows that the check would
     see it;
  3. the two programs, running: a design-2 lobby of a test-build host is shown to a test-build member and not to a
     release member (S-A), which holds no lobby afterwards. That a release host opens none is release_build.py's.
Needs `nm`.
"""
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import api_program as A  # noqa: E402

check = A.check
B = re.compile(r"(?:->|\.)design2\s*=(?!=)\s*([^;,]+)[;,]")
C = re.compile(r"\bcfg->host_stop_credit\s*=(?!=)\s*([^;]+);")
ONLY_TEST = ("gz_c_zb_credit_host", "gz_ct_fee")


def symbols(path):
    r = subprocess.run(["nm", path], capture_output=True, text=True)
    return {l.split()[-1] for l in r.stdout.splitlines() if l.strip()}


def text(cc, src, incs, test):
    """core/node/chanpart.c after the preprocessor, its own lines only (the headers' are another file's)."""
    f = os.path.join(src, "core", "node", "chanpart.c")
    r = subprocess.run([cc, "-E", "-std=gnu11"] + (["-DGZ_TEST_KINDS"] if test else []) + ["-I" + i for i in incs] + [f],
                       capture_output=True, text=True)
    out, own = [], False
    for l in r.stdout.splitlines():
        m = re.match(r'# \d+ "([^"]*)"', l)
        if m:
            own = os.path.basename(m.group(1)) == "chanpart.c"
        elif own:
            out.append(l)
    return r.returncode, "\n".join(out)


def looked_up(p, addr):
    """How member program p's look-up at the host `addr` ended (its state, or why it failed), and the lobbies shown."""
    st, q = p.call("POST", "/discovery/query", {"host": addr})
    g = None
    for _ in range(60):
        st, g = p.call("GET", "/discovery/queries/" + str((q or {}).get("query_id")))
        if g and g.get("state") != "asking":
            break
        time.sleep(0.5)
    return (g or {}).get("failed_because") or (g or {}).get("state"), (g or {}).get("lobbies") or []


def main():
    rel, tst, src, cc = sys.argv[1:5]
    incs = [i for a in sys.argv[5:] for i in a.split(";") if i]
    rs, ts = symbols(rel), symbols(tst)
    check(len(rs) > 100 and not [n for n in ONLY_TEST if n in rs], "the release program holds no host's gate answer and no reader of the frozen fee")
    check(all(n in ts for n in ONLY_TEST), "the check would see it: the test build holds it")

    code, r = text(cc, src, incs, False)
    check(code == 0 and "cmd_pay_send" in r, "the release text of the channel part is read (%d)" % code)
    b, c = [v.strip() for v in B.findall(r)], [v.strip() for v in C.findall(r)]
    check(b == ["0"], "S-B: a release channel's design2 is written once, 0", b)
    check(c == ["1u"], "S-C: a release channel engine's stop date is written once, the stand-in height long past", c)
    check("pay_open" not in r and "gz_c_zb_credit_host" not in r and "gz_ct_fee" not in r,
          "the release text opens no payment")
    code, t = text(cc, src, incs, True)
    check(code == 0 and "pay_open" in t and len(B.findall(t)) > 1 and len(C.findall(t)) > len(c),
          "the check would see it: the test text does (%d)" % code)

    h = A.Prog(tst, extra=["--test-kdf-floor"], dump=False)
    ps = [h]
    try:
        check(A.set_up(h), "a test-build host, set up", h.lines[-5:])
        k = h.wait_line(r"host key=([0-9a-f]{66})")
        addr = "%s@127.0.0.1:%d" % (k.group(1) if k else A.NOBODY_KEY, h.listen)
        draft = {"name": "d2", "target": 4, "minimum": 3, "listed": True, "deadline_at": int(time.time()) + 3600,
                 "claim_delay_blocks": 144}
        st, pv = h.call("POST", "/host/preview", draft)
        st, op = h.pcall("POST", "/host/lobbies", {"request_id": "ReleasePaysNone0001", "draft": draft,
                                                 "draft_digest": (pv or {}).get("draft_digest"),
                                                 "confirm_funding_sat": (pv or {}).get("funding_at_target_sat"), "passphrase": A.PASS})
        check(200 <= st < 300, "it opens a design-2 lobby", (st, op))
        for exe, extra, sees in ((tst, ["--test-kdf-floor"], True), (rel, [], False)):
            m = A.Prog(exe, role="member", extra=extra, dump=False)   # no standing link to that host: the look-up makes its own
            ps.append(m)
            check(A.set_up(m), "a %s member, set up" % ("test-build" if sees else "release"), m.lines[-5:])
            state, seen = looked_up(m, addr)
            # A release member drops the offer of a design-2 lobby (S-A), so its look-up ends with the host reached and
            # no answer it takes; "unreachable" would show nothing either, for no reason of S-A's.
            check(state == ("answered" if sees else "no_answer") and bool(seen) == sees,
                  "S-A: the test-build member is shown the lobby" if sees else "S-A: the release member is not", (state, seen))
            if not sees:
                st, l = m.call("GET", "/lobbies?show=all")
                check(st == 200 and "lob_" not in str(l), "and holds no lobby", (st, l))
    finally:
        for p in ps:
            p.stop()
    if A.fails:
        print("FAILED: %d" % len(A.fails))
        return 1
    print("PASS: a release build pays nothing over a factory's channel")
    return 0


if __name__ == "__main__":
    sys.exit(main())
