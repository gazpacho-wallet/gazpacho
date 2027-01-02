#!/usr/bin/env python3
"""T12 (second half), program_release_build (contract-v2.md section 12).

    python3 -I release_build.py PATH_TO_GAZPACHO PATH_TO_GAZPACHO_TEST WORK_DIR [PATH_TO_TEST_SIGNER_VECTORS
                                [PATH_TO_GAZPACHO_TEST_SOLO]]

The release `gazpacho`:
  - its symbols hold no seeded random source (the simulator's sim_rng_*), no
    test traffic (gzp_testping_*) and no test-kind code;
  - neither it nor gazpacho-test holds the signer's fixed-aux vectors build
    (decision K20): not the marker gz_sg_vectors_build_never_ship by name or
    by content, and no gz_sgv_* symbol. The fourth argument, a program that
    does link that build, shows the check would see it (review B of #71, L8);
  - neither it nor gazpacho-test holds any part of the test builds' own copies
    of the libraries that hold the solo tree's locks (SOLO-SWITCHES.md 7, step
    7; D-switch1-3 (b)): not a copy's mark, not a function only a copy has, not
    a line only the solo node or program says. The fifth argument, the solo test
    program, has each, so the check would see one;
  - it refuses every --test-* option: each name found in gazpacho-test is
    refused, and TEST_STRINGS must list each such name (Slice 1.5 P0), so the
    release binary is searched for all of them and for any --test-* at all;
  - kind 32767 is never delivered: a test-build member's pings to a release
    host stay unanswered while the connection stays up. The release host is
    set up through its local API (B3: the encrypted storage, the API before
    the unlock); its sealed journal is read with gazpacho-test's dump.
Needs `nm` (binutils).
"""
import os
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import http.client  # noqa: E402
import json  # noqa: E402
import socket  # noqa: E402

from gzp_harness import Checks, Proc, dump_journal, kill_all, peer_id, ping_payloads, run  # noqa: E402

check = Checks()
FORBIDDEN = re.compile(r"sim_rng|sim_chacha|gzp_testping|gzp_standin_fail_at|gzp_standin_put_restore|gzp_standin_test_hooks|gzp_keys_lobby_raw|gz_sg_test_hold|gz_sg_test_balance|gzp_run_clock|gzst_sg_|gzst_sweep|gz_c_zb_credit_host|gz_ct_fee")
# (gzst_sg_, gzst_sweep: the operation behind signer purpose 0x0612, which is off, and its test adapter; no program
# build has them, the test build included, so they are not in IN_TEST: signer_msweep_off_guard is their other half.)
# Each name the release check looks for, and that the test build does have, so
# that each half of the check can fail (review of PR 27, M5).
IN_TEST = ("gzp_keys_lobby_raw", "gzp_testping", "gzp_standin_fail_at", "gzp_standin_put_restore", "gzp_standin_test_hooks", "gz_sg_test_hold", "gz_sg_test_balance",
           "gzp_run_clock", "gz_c_zb_credit_host", "gz_ct_fee")
TEST_STRINGS = (b"--test-pings", b"--test-ready-cap", b"--test-log-sends", b"--test-frame-log", b"key-secret epoch=", b"test-send kind=", b"--test-timer-ms", b"--test-start-delay-ms", b"--test-start-hold-file", b"--test-node-error-at",
                b"--test-drop-view", b"--test-hold-request", b"--test-funds", b"--test-idle-ms", b"--test-idle-lock-div", b"test-il-holds", b"--test-gate-failed",
                b"tests only (gazpacho-test)", b"test-timer fired", b"payload=%s", b"ping-payload",
                b"--test-plan-once", b"--test-cut-after-mark", b"test-plan ok=", b"test-cut after=",
                # the host's timeout sweep and the one-coin spend (program/sweep.c, test build only)
                b"--test-sweep", b"--test-sweep-force", b"--test-sweep-to", b"--test-owed", b"--test-host-recovery",
                b"--test-close-amount", b"--test-close-force-propose", b"--test-close-refuse", b"--test-close-drop-answer",
                b"--test-close-bad-answer", b"--test-close-skip-h23", b"--test-close-answer-balance",
                b"--test-spend-coin", b"sweep-spend", b"spend-coin",
                # rev206b M-2: the design-2 payment switch and its decoded-invoice log (test builds only)
                b"--test-pay-live", b"--test-pay-refuse", b"pay-test-invoice decoded=", b"pay-test-invoice signed=",
                # SL2-E4, SL2-E5: the payer's short final expiry, the kill after a channel message, the
                # journal dump's money lines (test builds only)
                b"--test-final-cltv-short", b"--test-kill-after-send", b"test-kill after-send kind=",
                b"test-kill exit kind=", b"journal-chan type=", b"journal-pay-out hash=",
                # S3-4 fix round 1: the funding watch answered by hand, the kill before a record, the chain view's
                # word on a watch, the journal dump's spender line (test builds only)
                b"--test-watch-by-hand", b"--test-crash-before-record", b"test-crash before-record type=",
                b"test-chain-watch %s vout=", b"journal-chan-spend channel=", b"journal-chan-pen channel=",
                b"--test-lock-after-drop", b"--test-lock-after-command", b"locked-memory node-zero",
                b"test-key-secret epoch=", b"--test-node-error-on-command",  # P8: the key port's position check, gazpacho-test only
                # Slice 1.5 P6, the host's funding fault switches (program/faults.c)
                # the secret scan's flag and recorder (diagnostics 8.3, DG-T18), the planted controls, the overhead lines
                b"--test-secrets-out", b"secret %.40s", b"--test-diag-plant", b"diag-overhead steps=",
                b"--test-diag-leak", b"test-diag-leak %.*s",
                b"--test-diag-limit-ms", b"diag-posix journal=", b"--test-diag-dump", b"diag-keyport secret=",
                b"--test-never-fund", b"test-never-fund held",
                b"--test-fund-after-blocks", b"test-fund-late held", b"test-fund-late sent",
                b"--test-replace-funding", b"test-replace-funding sent",
                b"--test-funding-rate", b"test-funding-rate plan", b"--test-funding-child", b"test-funding-child package",
                b"--test-withhold-ack", b"test-withhold-ack dropped",
                b"--test-replay-propose", b"test-replay-propose sent", b"test-replay-propose answer",
                b"--test-abort-after-partials", b"test-abort-after-partials cancel", b"--test-unfinished-ms",
                b"test-abort-after-partials retry", b"in0=%s:%u must=%s txid=%s",
                b"--test-abort-reuse-outpoint",
                # SL2-E1a, E1b: the channel port, the test channel commands and the chain-spend line
                b"test-broadcast-package len=",
                b"test-broadcast-raw len=", b"test-chain-spend vout=", b"test-chain-unspend vout=", b"chan-keys role=",
                b"chan-opened",
                b"chan-status",
                # Slice 1.5 P0: every other --test-* name the test build knows (program/options.c)
                b"--test-ping-ms", b"--test-crash-at-ping", b"--test-crash-after-save", b"--test-crash-after-record",
                b"--test-crash-after-counter", b"--test-crash-before-confirm", b"--test-exit-after-send",
                b"--test-kill-at", b"--test-power-cut-at", b"--test-stop-at-restart",
                b"--test-storage-fail-at", b"--test-sync-fail-at", b"--test-cut-fail", b"--test-cut-after-derive",
                b"--test-node-error-always", b"--test-listen-during-start", b"--test-max-conns",
                b"--test-burst", b"--test-oversize-send", b"--test-big-reply", b"--test-drop-kind",
                b"--test-engines", b"--test-commands", b"--test-append-batch", b"--test-dump-journal",
                b"--test-standin-store", b"--test-restore-from", b"--test-start-as-restore",
                b"--test-entropy-hex", b"--test-passphrase-file", b"--test-kdf-floor",
                b"--test-key-store", b"--test-stay-locked", b"lwatch-test-chain-spend",
                b"--test-seed-check", b"--test-reveal-check", b"--test-check-forged",
                b"--test-delay-boundary", b"--test-manual-clock",
                # journal step 1 (#315): another build's snapshots, and the whole-snapshot mode (test builds only)
                b"--test-layout-skew", b"--test-whole-snapshots",
                b"--test-sign-delay-ms", b"--test-sign-outcome", b"--test-sign-tick-ms",
                b"--test-chain-small", b"--test-chain-watches", b"--test-chain-backlog",
                b"--test-chain-monitor-ms", b"--test-no-block-poll",
                b"--test-regtest",
                b"--test-clock-ahead", b"test-clock ahead=",   # the run's clock (program/runclock.h)
                # the hostile-host suite (tests/hostile, THREAT-MODEL-2 section 5): the host withholds the result
                b"--test-withhold-result", b"test-withhold-result dropped",
                # journal step 1 (spec/journal.md 9.5): whole snapshots as before the step, and another build's layout
                b"--test-whole-snapshots", b"--test-layout-skew",
                # discovery piece 3 (spec/local-api.md 21.1): the built-in host list for tests and the listing signature hook
                b"--test-disc-builtin", b"disc-sig-wanted what=", b"disc-sig-in result=", b"disc-lie-index",
                b"disc-lie how=", b"disc-anchor result=")
# Each fault switch (Slice 1.5 P6), by name, with its value if it takes one: the release build refuses it.
FAULT_SWITCHES = (("--test-never-fund",), ("--test-fund-after-blocks", "40"), ("--test-replace-funding", "300"),
                  ("--test-funding-rate", "50"), ("--test-funding-child", "200"), ("--test-withhold-ack",),
                  ("--test-replay-propose",), ("--test-abort-after-partials",), ("--test-abort-reuse-outpoint",),
                  ("--test-unfinished-ms", "20000"), ("--test-withhold-result", "tier"),
                  # SL2-E4, each with a value it takes in the test build
                  ("--test-final-cltv-short", "1"), ("--test-kill-after-send", "fulfill:1"))
# In both builds: the key port's command gate runs on every USER_COMMAND (review of PR 53, H1).
BOTH_STRINGS = (b"key-scope-open scope=", b"key-join-armed scope=", b"key-scope-closed scope=",
                b"key-join-granted scope=", b"key-join-grant-used ok=")

# Any --test-* option name, as it stands in a binary (Slice 1.5 P0): the
# registry above must hold every one the test build has, so it cannot fall
# behind the options again. It assumes each name is written out whole, in
# lower case, as program/options.c does; a name put together at run time
# ("--test-%s") would not be seen.
OPTION_NAME = re.compile(rb"--test-[a-z0-9]+(?:-[a-z0-9]+)*")


def option_names(blob):
    """Every --test-* option name in a binary, sorted."""
    return sorted(set(m.group(0).decode() for m in OPTION_NAME.finditer(blob)))


def unregistered(blob, registry):
    """The --test-* names in a binary that the registry does not list."""
    return [n for n in option_names(blob) if n.encode() not in registry]


VECTORS_NAME = re.compile(r"^(gz_sg_vectors_build_never_ship|gz_sgv_)")
VECTORS_TEXT = b"gazpacho signer vectors build: never ship"
# What only the test builds' own copies and the solo node and program over them have: each copy's mark, the host's solo
# proposal, the signer's solo rebuild, the node's form of a factory; and the lines only they say.
SOLO_NAMES = ("gz_tree_solo_copy", "gz_sg_solo_copy", "gz_fund_solo_copy", "gz_tree_solo_propose", "gz_tree_solo_place_end",
              "sg_rebuild_solo", "sg_solo_shape", "gz_node_factory_form")
SOLO_STRINGS = (b"sign-refused-not-solo", b"not the test copies of the libraries")


def symbols(path):
    r = subprocess.run(["nm", "-C", path], capture_output=True, text=True)
    if r.returncode != 0:
        r = subprocess.run(["nm", "-D", path], capture_output=True, text=True)
    return [l.split()[-1] for l in r.stdout.splitlines() if l.strip()]


def api(port, method, path, body=None, session=None):
    c = http.client.HTTPConnection("127.0.0.1", port, timeout=120)
    h = {"Host": "127.0.0.1:%d" % port, "Sec-Fetch-Site": "same-origin", "Sec-Fetch-Mode": "cors", "Sec-Fetch-Dest": "empty"}
    if method != "GET":
        h["Origin"] = "http://127.0.0.1:%d" % port
    if session:
        h["X-Gazpacho-Session"] = session
    data = json.dumps(body) if body is not None else None
    if data:
        h["Content-Type"] = "application/json"
    c.request(method, "/api/v1" + path, data, h)
    r = c.getresponse()
    raw = r.read()
    c.close()
    return r.status, (json.loads(raw) if raw else None)


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def main():
    rel, tst, work = (os.path.abspath(a) for a in sys.argv[1:4])
    vect = os.path.abspath(sys.argv[4]) if len(sys.argv) > 4 else None
    solo = os.path.abspath(sys.argv[5]) if len(sys.argv) > 5 else None
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    procs = []
    try:
        rs, ts = symbols(rel), symbols(tst)
        bad = sorted(s for s in rs if FORBIDDEN.search(s))
        check(len(rs) > 100 and not bad, "the release binary names no seeded source and no test code %s" % bad[:5])
        missing = [n for n in IN_TEST if not any(n in s for s in ts)]
        check(not missing, "the check would see them: the test build has each of %s (missing %s)" % (IN_TEST, missing))
        # Review B of PR 27 (B4, B6): not even the names of the test options,
        # their usage lines, the test timer's line, or a format that prints
        # message bytes. Each is in the test build, so each half can fail.
        with open(rel, "rb") as f:
            relb = f.read()
        with open(tst, "rb") as f:
            tstb = f.read()
        leaked = [n.decode() for n in TEST_STRINGS if n in relb]
        check(not leaked, "the release binary holds no test option name, test usage line, test-timer line or "
                          "payload format %s" % leaked)
        names = option_names(tstb)
        # An option name is matched whole: --test-sweep is not seen inside --test-sweep-force.
        unseen = [n.decode() for n in TEST_STRINGS
                  if (n.decode() not in names if n.startswith(b"--test-") else n not in tstb)]
        check(not unseen, "the check would see them: the test build has each (missing %s)" % unseen)
        # P0: the registry holds every --test-* name the test build has, and
        # the release binary holds none, registered or not.
        check(len(names) > 40, "the test build's --test-* names are found (%d)" % len(names))
        late = unregistered(tstb, TEST_STRINGS)
        check(not late, "TEST_STRINGS lists every --test-* name of the test build (missing %s)" % late)
        check(not option_names(relb), "the release binary holds no --test-* name at all %s" % option_names(relb))
        # The checks would see a new, unlisted name: one written into a copy
        # of the release binary between other strings, as a compiler keeps it.
        planted = relb + b"\0usage:  --test-p0-unlisted-name N   a new switch\0"
        check(unregistered(planted, TEST_STRINGS) == ["--test-p0-unlisted-name"] and
              option_names(planted) == ["--test-p0-unlisted-name"],
              "the checks would see an unlisted --test-* name in a binary")
        absent = [n.decode() for n in BOTH_STRINGS if n not in relb or n not in tstb]
        check(not absent, "the key port's command gate is in both builds (missing %s)" % absent)
        # The signer's vectors build, by symbol and by the marker's text, in
        # the release program and in the test program alike.
        for name, syms, blob in (("gazpacho", rs, relb), ("gazpacho-test", ts, tstb)):
            hits = sorted(s for s in syms if VECTORS_NAME.match(s))
            check(not hits and VECTORS_TEXT not in blob,
                  "%s holds no part of the signer's vectors build %s" % (name, hits[:5]))
        if vect:
            with open(vect, "rb") as f:
                vb = f.read()
            vs = symbols(vect)
            check(any(VECTORS_NAME.match(s) for s in vs) and VECTORS_TEXT in vb,
                  "the check would see it: test_signer_vectors holds the marker by name and by text")
        else:
            check(False, "no vectors-build program given: the check cannot show it would see one")
        # The test builds' own copies of the solo tree's libraries: in neither program, by symbol or by text.
        for name, syms, blob in (("gazpacho", rs, relb), ("gazpacho-test", ts, tstb)):
            hits = sorted(s for s in syms if any(n in s for n in SOLO_NAMES)) + [t.decode() for t in SOLO_STRINGS if t in blob]
            check(not hits, "%s holds no part of the test builds' copies of the solo tree's libraries %s" % (name, hits[:5]))
        if solo:
            with open(solo, "rb") as f:
                sb = f.read()
            ss = symbols(solo)
            # sg_rebuild_solo is the signer's own (no public name): a release build may inline it away, the marks never
            lost = [n for n in SOLO_NAMES if n != "sg_rebuild_solo" and not any(n in s for s in ss)] + \
                   [t.decode() for t in SOLO_STRINGS if t not in sb]
            check(not lost, "the check would see them: the solo test program has each (missing %s)" % lost)
        else:
            check(False, "no solo test program given: the check cannot show it would see a copy")
        code, out = run(rel, "--data-dir", os.path.join(work, "x"), "--role", "host", "--no-chain",
                        "--test-pings", "1")
        check(code == 2 and "only in the test build" in out and not os.path.exists(os.path.join(work, "x")),
              "the release build refuses --test-* (exit %s)" % code)
        # and the rehearsal's short idle sign-out (tools/slice1-run.py --idle-ms): test build only
        for sw in FAULT_SWITCHES + (("--test-idle-ms", "5000"),):
            code, out = run(rel, "--data-dir", os.path.join(work, "x"), "--role", "host", "--no-chain", *sw)
            check(code == 2 and ("%s exists only in the test build" % sw[0]) in out and
                  not os.path.exists(os.path.join(work, "x")),
                  "the release build refuses %s (exit %s)" % (sw[0], code))
        # P0: every --test-* name the test build knows, each alone and with a
        # value, is refused before the data folder is made.
        wrong = []
        for n in names:
            for sw in ((n,), (n, "1")):
                code, out = run(rel, "--data-dir", os.path.join(work, "x"), "--role", "host", "--no-chain", *sw)
                if not (code == 2 and ("gazpacho: %s exists only in the test build" % n) in out and
                        not os.path.exists(os.path.join(work, "x"))):
                    wrong.append((" ".join(sw), code))
        check(names and not wrong, "the release build refuses each of the test build's %d --test-* names %s"
              % (len(names), wrong[:5]))

        # The release host: its first run through the local API (B3).
        pf = os.environ.get("GZP_TEST_PASSPHRASE_FILE")
        pw = open(pf).read().strip() if pf else "gazpacho release-build test passphrase, signet only"
        hdir = os.path.join(work, "host")
        iport = free_port()
        os.environ["XDG_RUNTIME_DIR"] = work
        host = Proc("release-host", [rel, "--data-dir", hdir, "--role", "host", "--listen", "127.0.0.1:0", "--no-chain",
                                     "--interface-port", str(iport)], logs)
        procs.append(host)
        check(host.wait_for(r"interface listening") is not None and host.find(r"host key=")[0] is None,
              "the release host serves its interface, locked, before any node")
        page = open(os.path.join(hdir, "first-run.html")).read()
        tok = re.search(r"#start=([A-Za-z0-9_-]{43})", page).group(1)
        st, sess = api(iport, "POST", "/session/start", {"start_token": tok})
        st, c = api(iport, "POST", "/wallet/create", {"confirm": "create_wallet", "passphrase": pw, "confirm_passphrase": pw},
                    sess and sess.get("session"))
        check(st == 200 and c and len(c.get("words", [])) == 24, "the release host is set up through its API (%s)" % st)
        k = host.wait_for(r"host key=([0-9a-f]{66})", timeout=120)
        m = host.wait_for(r"listening address=127\.0\.0\.1:(\d+)")
        if not (k and m):
            check(False, "the release host listens")
            return 1
        # rev447b L0 (terms.md 9; local-api.md 15.1; D-cdelay-9): a release build opens no design-2 lobby. A draft
        # that names a claim delay is refused whatever the value, at the preview and at the opening: a build that
        # passed the field over would open another lobby (an INTERIM one) than the host asked for.
        s = sess and sess.get("session")
        base = {"name": "x", "target": 3, "minimum": 3, "deadline_at": int(time.time()) + 3600}
        st, pv = api(iport, "POST", "/host/preview", base, s)
        check(st == 200 and pv and pv.get("draft_digest") and pv.get("as_members_see_it") and
              "bad_terms" not in (pv.get("cannot_open_because") or []),
              "the release host makes terms of a draft without claim_delay_blocks (%s)" % st)
        plain = (pv or {}).get("draft_digest")
        wrong = []
        for cd in (144, 143, 288, 1008, 1, 0, -1, 65535, 65536):
            st, cv = api(iport, "POST", "/host/preview", dict(base, claim_delay_blocks=cd), s)
            if not (st == 200 and cv and cv.get("can_open") is False and cv.get("cannot_open_because") == ["bad_terms"] and
                    cv.get("as_members_see_it") is None and cv.get("draft_digest") is None):
                wrong.append((cd, st, cv))
        check(not wrong, "the release host refuses every draft with claim_delay_blocks: bad_terms, no terms %s" % wrong[:2])
        for _ in range(5):
            st, e = api(iport, "POST", "/host/lobbies",
                        {"request_id": "OpenClaimDelayRel001", "draft": dict(base, claim_delay_blocks=144),
                         "draft_digest": plain, "confirm_funding_sat": (pv or {}).get("funding_at_target_sat"),
                         "passphrase": pw}, s)
            if st != 429:
                break
            time.sleep((((e or {}).get("params") or {}).get("retry_after_s") or 1) + 0.05)
        check(st == 409 and e and e.get("code") == "bad_terms", "and opens no lobby for one: 409 bad_terms (%s %s)" % (st, e))
        st, hl = api(iport, "GET", "/host/lobbies", None, s)
        check(st == 200 and "lob_" not in json.dumps(hl), "no lobby is hosted afterwards (%s %s)" % (st, hl))
        mem = Proc("test-member", [tst, "--data-dir", os.path.join(work, "m"), "--role", "member", "--name", "m",
                                   "--no-chain", "--no-interface", "--reconnect-ms", "100",
                                   "--connect", "%s@127.0.0.1:%s" % (k.group(1), m.group(1)),
                                   "--test-pings", "5", "--test-ping-ms", "50"], logs)
        procs.append(mem)
        check(mem.wait_for(r"connected peer=%s" % peer_id(k.group(1))) is not None,
              "a test-build member connects to the release host")
        time.sleep(2)
        check(mem.count(r"disconnected") == 0 and host.count(r"disconnected") == 0,
              "the connection stays up (an unknown odd kind is ignored)")
        host.stop()
        pings = ping_payloads(dump_journal(hdir, tst))
        # Delivery would leave a ping record: the release adapter extracts
        # record 1 of kind 32767 like the test build's, and its node saves it.
        check(mem.count(r"pong peer=") == 0 and not pings,
              "its kind-32767 pings never reach the release node (no ping record in its journal)")

    finally:
        kill_all(procs)
    return check.result("release build", logs)


if __name__ == "__main__":
    sys.exit(main())
