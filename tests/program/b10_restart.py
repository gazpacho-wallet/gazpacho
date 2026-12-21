#!/usr/bin/env python3
"""program_b10_restart (spec/local-api.md 4.10 IL-8, storage-encryption.md
8.7.2 B10; T-B0-5's restart variant): a released, unremoved incoming payment
is in the sealed deadline list from the batch of its release, and a wallet
that crashes right after the release restarts locked with the entry, its
deadline the design-2 unlock_by.

Three programs as program_pay_live (--test-pay-live, no chain, test
commands): a payer member, the host and a payee member that has a key
store (so a bundle). The host drops every update_fulfill_htlc it receives
(--test-drop-kind 1036), so the payee's payment stays released and never
settles: the payee keeps the secret and the host the payment.

  1. the payer pays 1,000 sat; the payee releases: its bundle is written with
     one B10 entry, kind payment, its channel and h, deadline
     go_on_chain_by(h) below h; the payee's balance is unchanged (not
     settled), and so is the payer's on the host's side;
  2. the payee is killed (SIGKILL) and started again, locked
     (--test-stay-locked): its locked watcher reads B10 with the same entry,
     unlock_by = that deadline;
  3. the bundle holds no amount: the payment's 1,000,000 msat and 1,000 sat
     values appear in no deadline line (B10 holds heights and local numbers
     only);
  4. (revlbb M3, L4; revlba M-3) before the kill, the payee's holds as the
     idle lock reads them from the node (the test line il-holds): one
     payment_claim of exactly 1,000 sat with go_on_chain_by(h) = h - ((B-1)
     + (n+1)A + M), then chain_in_doubt (one chain source, D-235-4); the
     manual lock over the node answers deadline_pending_unwatched (before
     Q11) with that amount and deadline, and lifts the freeze. The payer,
     with nothing released, would lock. After the restart the locked status
     serves watching.unlock_by = that deadline with the headline
     payment_secret_released, at_risk, and no unlock-needed line is written
     before unlock_by - WAKE_LEAD.

The entry's removal when the payment ends is not shown here: a host that
dropped the fulfil refuses the payee's next commitment (the fault is not a
lost connection), so the payment never settles in this fixture.

  5. (journal step 1, reviews A and B of #315, M1 and M3) the payee, with
     its bundle (one B10 entry) and penalty file, started by a build whose
     snapshot structs are 8 bytes smaller (--test-layout-skew smaller):
     version_mismatch (spec/journal.md 5 step 7). The watch bundle, the
     penalty file, the watcher's log and every file of the key store (the
     penalty file's store record) are byte for byte as before, and the
     journal gains one incarnation entry and no batch. The keys are dropped;
     the locked watcher runs from the bundle (B10, unlock_by = the
     deadline); status answers node_stopped / version_mismatch with the
     watcher's unlock_by; an unlock with the right passphrase is refused with
     the same answer and nothing unlocks (review A of #315, re-check 1, L7);
     a stop exits 9.
  6. (review A of #315, re-check 1, L8; review B, L-R1) a copy of that
     folder and key store with no penalty entry (its penalty file removed),
     headless: the locked watcher holds no channel but the bundle's deadline,
     and the program stays up until the stop, which exits 9.

Usage: b10_restart.py <gazpacho-test> <workdir>"""
import hashlib
import json
import os
import shutil
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import composite as C  # noqa: E402
from gzp_harness import TEST_PASSPHRASE, Checks, Proc, cmd, dump_journal, free_port, kill_all, peer_id  # noqa: E402

check = Checks()
FUND = 300000
AMOUNT = 1000
FULFILL_KIND = 1036   # update_fulfill_htlc (core/node/chanpart.c)
# core/node/chanpart.c's payment terms: n = GZ_NODE_EXIT_MAX_DEPTH + 3, A, B, M
PAY_N, PAY_A, PAY_B, PAY_M = 8 + 3, 6, 3, 14
IL_REFUSE_DEADLINE, IL_DROP = 5, 2   # gazpacho/idle_lock.h
K_PAYMENT_CLAIM, K_CHAIN_IN_DOUBT = 1, 4


def go_on_chain_by(h):
    return h - ((PAY_B - 1) + (PAY_N + 1) * PAY_A + PAY_M)
u64 = lambda v: struct.pack(">Q", v)  # noqa: E731


EXIT_VERSION = 9   # program/gzp.h GZP_EXIT_VERSION


def watch_files(folder, store):
    """sha256 of the watch files of a data folder and every file of its key store."""
    out = {}
    for d, names in ((folder, [n for n in os.listdir(folder) if n.startswith("watch.")]),
                     (store, sorted(os.listdir(store)))):
        for n in names:
            p = os.path.join(d, n)
            if os.path.isfile(p):
                with open(p, "rb") as fh:
                    out[os.path.join(os.path.basename(d), n)] = hashlib.sha256(fh.read()).hexdigest()
    return out


def locked_status(port, timeout=20):
    """GET /api/v1/status with no session (the locked shape, 4.7)."""
    import http.client
    import json
    end = time.time() + timeout
    while time.time() < end:
        try:
            c = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
            c.request("GET", "/api/v1/status", None, {"Host": "127.0.0.1:%d" % port, "Sec-Fetch-Site": "same-origin",
                                                      "Sec-Fetch-Mode": "cors", "Sec-Fetch-Dest": "empty"})
            r = c.getresponse()
            raw = r.read()
            c.close()
            if r.status == 200:
                j = json.loads(raw)
                if (j.get("watching") or {}).get("unlock_by"):
                    return j
        except (OSError, ValueError):
            pass
        time.sleep(0.2)
    return None


def api_post(port, path, body):
    """POST /api/v1<path> with no session; (status, JSON or None)."""
    import http.client
    c = http.client.HTTPConnection("127.0.0.1", port, timeout=120)
    c.request("POST", "/api/v1" + path, json.dumps(body),
              {"Host": "127.0.0.1:%d" % port, "Origin": "http://127.0.0.1:%d" % port, "Sec-Fetch-Site": "same-origin",
               "Sec-Fetch-Mode": "cors", "Sec-Fetch-Dest": "empty", "Content-Type": "application/json"})
    r = c.getresponse()
    raw = r.read()
    c.close()
    try:
        return r.status, (json.loads(raw) if raw else None)
    except ValueError:
        return r.status, None


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    procs = []
    try:
        run(exe, work, logs, procs)
    finally:
        kill_all(procs)
    return check.result("b10_restart", logs)


def run(exe, work, logs, procs):
    store = os.path.join(work, "payee-keystore")
    os.makedirs(store)
    hc = Proc("host", [exe, "--data-dir", os.path.join(work, "host"), "--role", "host", "--listen", "127.0.0.1:0",
                       "--name", "hostpay", "--no-chain", "--no-interface", "--test-commands", "--test-pay-live",
                       "--test-drop-kind", str(FULFILL_KIND)], logs, stdin=True)
    procs.append(hc)
    hkey = hc.wait_for(r"host key=([0-9a-f]{66})").group(1)
    port = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)").group(1)

    def member_proc(name, folder, extra=(), ui=("--no-interface",)):
        p = Proc(name, [exe, "--data-dir", os.path.join(work, folder), "--role", "member", "--name", folder,
                        "--no-chain"] + list(ui) + ["--test-commands", "--test-pay-live", "--reconnect-ms", "100",
                        "--connect", "%s@127.0.0.1:%s" % (hkey, port)] + list(extra), logs, stdin=True)
        procs.append(p)
        return p

    pa = member_proc("payer", "payer")
    pb = member_proc("payee", "payee", ("--test-key-store", store))
    for p, who in ((pa, "payer"), (pb, "payee")):
        check(p.wait_for(r"connected peer=%s" % peer_id(hkey), timeout=20) is not None, "%s connects" % who)

    def keys(p, role, scope, index, c):
        mark = p.mark()
        p.send(cmd(C.CH_KEYS, (12, scope), (14, index), (16, c)))
        m = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark)
        return C.fields(m.group(1)) if m else None

    def bp(k):
        return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

    def open_channel(mp, name, scope, c, fund):
        index, cc = struct.pack(">I", 3), struct.pack(">I", c)
        hk, mk = keys(hc, "host", scope, index, cc), keys(mp, "member", scope, index, cc)
        mkey = mp.wait_for(r"member key=([0-9a-f]{66})").group(1)
        mm = mp.mark()
        mp.send(cmd(C.SET_CONDITIONS, (12, struct.pack(">BHQIIIHBB", 0, 0, 0, C.FEE_CAP, 0, 0, 0, 0, 0)),
                    (14, struct.pack(">I", 0))))
        check(mp.wait_for(r"command-result .*status=200", start=mm, timeout=10) is not None,
              "%s saves conditions with a fee cap" % name)
        extra = [(30, u64(fund))] if fund else []
        mm, hm = mp.mark(), hc.mark()
        mp.send(cmd(C.CH_OPEN, (12, bytes.fromhex(hkey)), (14, scope), (16, index), (18, cc),
                    (20, bytes.fromhex(hk["factory"])), (22, bp(hk)), *extra))
        mo = mp.wait_for(r"node-log chan-opened channel=(\w+) role=member", start=mm)
        hc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(mkey)), (14, scope), (16, index), (18, cc),
                    (20, bytes.fromhex(mk["factory"])), (22, bp(mk)), (24, bytes.fromhex(mk["K"])),
                    (26, bytes.fromhex(mk["payout"])), *extra))
        if not mo:
            check(False, "%s's channel opens" % name)
            return None
        chan = mo.group(1)
        ok = hc.wait_for(r"node-log chan-own channel=%s n=0" % chan, start=hm, timeout=20) is not None and \
            mp.wait_for(r"node-log chan-signed-other channel=%s n=0" % chan, start=mm, timeout=20) is not None
        check(ok, "%s's channel: commitment 0 on both sides" % name)
        return chan

    ca = open_channel(pa, "payer", bytes([0x31]) * 32, 7, FUND)
    cb = open_channel(pb, "payee", bytes([0x31]) * 32, 8, 0)
    if not (ca and cb):
        return

    def status(p, chan):
        mark = p.mark()
        p.send(cmd(C.CH_STATUS, (12, bytes.fromhex(chan))))
        m = p.wait_for(r"node-log (chan-status .*)", start=mark)
        C.wait_results(p, mark, 1)
        return C.fields(m.group(1)) if m else {}

    def call(p, code, *args):
        mark = p.mark()
        p.send(cmd(code, *args))
        r = C.wait_results(p, mark, 1)
        return mark, (r[0] if r else None)

    # 1. the payment: released by the payee, its fulfil dropped by the host
    bmark = pb.mark()
    im, r = call(pb, C.PAY_INVOICE, (12, u64(AMOUNT)), (14, u64(3600)))
    check(r is not None and r[0] == 201, "the payee issues an invoice of %d sat (%s)" % (AMOUNT, r))
    dec = pb.wait_for(r"node-log pay-test-invoice decoded=([0-9a-f]{342})", start=im, timeout=5)
    if not dec:
        check(False, "the invoice's decoded form")
        return
    inv = bytes.fromhex(dec.group(1))
    _, r = call(pa, C.PAY_SEND, (12, inv), (14, u64(10000)), (16, u64(AMOUNT)), (18, u64(AMOUNT + 10)))
    check(r is not None and r[0] == 202, "the payer sends it (%s)" % (r,))
    dl = pb.wait_for(r"bundle-deadline kind=1 payment=(\d+) channel=(\d+) h=(\d+) by=(\d+)", start=bmark, timeout=30)
    check(dl is not None, "the payee's release puts one B10 entry in its bundle")
    if not dl:
        return
    pay_id, ch, h, by = (int(x) for x in dl.groups())
    check(0 < by < h and by == go_on_chain_by(h),
          "B10's deadline is exactly go_on_chain_by(h) = h - 88 (h=%d, by=%d)" % (h, by))
    wr = pb.wait_for(r"bundle-written factories=0 counter=(\d+) bytes=\d+ deadlines=1\b", start=bmark, timeout=10)
    check(wr is not None, "the bundle is written with the entry (no factory, one deadline)")
    n = pb.wait_for(r"bundle-deadlines n=1 unlock_by=(\d+)", start=bmark, timeout=5)
    check(n is not None and int(n.group(1)) == by, "the payee's unlock_by is that deadline")
    time.sleep(1.0)
    pbal, hbal = int(status(pb, cb).get("member_balance", -1)), int(status(hc, ca).get("member_balance", -1))
    check(pbal == 0, "not settled: the payee's balance is still 0 (%d)" % pbal)
    check(hbal == FUND - AMOUNT, "the payer's side: the host holds the payer's %d sat in flight (%d)" % (AMOUNT, hbal))
    check(pb.count(r"bundle-deadlines n=0", start=bmark) == 0, "the entry is not removed while the payment stays")

    # 4. the holds at their source, and the manual lock over the node
    mark = pb.mark()
    pb.send("il-holds")
    hl = pb.wait_for(r"test-il-holds items=(\d+) round=(\d+) open=(\d+) duty=(\d+) amount=(\d+) earliest=(\d+)",
                     start=mark, timeout=10)
    check(hl is not None and hl.groups() == ("2", "0", "0", "0", str(AMOUNT), str(by)),
          "the payee's holds: two items, %d sat, earliest %d (%s)" % (AMOUNT, by, hl.groups() if hl else None))
    it0 = pb.wait_for(r"test-il-item i=0 kind=(\d+) amount=(\d+) by=(\d+) h=(\d+)", start=mark, timeout=5)
    check(it0 is not None and it0.groups() == (str(K_PAYMENT_CLAIM), str(AMOUNT), str(by), str(h)),
          "first: payment_claim, exactly %d sat, by go_on_chain_by(h), h (%s)" % (AMOUNT, it0.groups() if it0 else None))
    it1 = pb.wait_for(r"test-il-item i=1 kind=(\d+)", start=mark, timeout=5)
    check(it1 is not None and it1.group(1) == str(K_CHAIN_IN_DOUBT), "then chain_in_doubt (one chain source)")
    mn = pb.wait_for(r"test-il-manual answer=(-?\d+) frozen=(\d+) items=(\d+) amount=(\d+) earliest=(\d+)",
                     start=mark, timeout=5)
    check(mn is not None and mn.groups() == (str(IL_REFUSE_DEADLINE), "0", "2", str(AMOUNT), str(by)),
          "the manual lock is refused before Q11 with %d sat by %d, the freeze lifted (%s)"
          % (AMOUNT, by, mn.groups() if mn else None))
    mark = pa.mark()
    pa.send("il-holds")
    hp = pa.wait_for(r"test-il-holds items=(\d+) .*amount=(\d+)", start=mark, timeout=10)
    mp = pa.wait_for(r"test-il-manual answer=(-?\d+)", start=mark, timeout=5)
    check(hp is not None and hp.group(1) == "0" and mp is not None and mp.group(1) == str(IL_DROP),
          "the payer, nothing released: no hold, the manual lock would drop (%s %s)"
          % (hp.groups() if hp else None, mp.groups() if mp else None))

    # 2. the crash right after the release; an unlocked start whose payment engine is held
    # (revlbb N1: --test-pay-refuse, its saved record refused as rev206b L-1's); then the locked restart
    pb.p.kill()
    pb.exit_code()
    hp = member_proc("payee-held", "payee", ("--test-key-store", store, "--test-pay-refuse"))
    check(hp.wait_for(r"start steps=\d+", timeout=30) is not None, "the held start finishes")
    mark = hp.mark()
    hp.send("il-holds")
    hh = hp.wait_for(r"test-il-holds items=(\d+) round=\d+ open=\d+ duty=\d+ amount=(\d+) earliest=(\d+)",
                     start=mark, timeout=10)
    it0 = hp.wait_for(r"test-il-item i=0 kind=(\d+) amount=(\d+) by=(\d+) h=(\d+)", start=mark, timeout=5)
    mn = hp.wait_for(r"test-il-manual answer=(-?\d+) frozen=(\d+)", start=mark, timeout=5)
    check(hh is not None and hh.groups() == ("2", str(AMOUNT), str(by)),
          "held engine: the saved record's released payment still holds, %d sat by %d (%s)"
          % (AMOUNT, by, hh.groups() if hh else None))
    check(it0 is not None and it0.groups() == (str(K_PAYMENT_CLAIM), str(AMOUNT), str(by), str(h)),
          "held engine: payment_claim of exactly %d sat, go_on_chain_by(h), h (%s)" % (AMOUNT, it0.groups() if it0 else None))
    check(mn is not None and mn.groups() == (str(IL_REFUSE_DEADLINE), "0"),
          "held engine: the manual lock is refused, the freeze lifted (%s)" % (mn.groups() if mn else None,))
    pj = hp.wait_for(r"test-il-params (\{.*\})$", start=mark, timeout=5)
    ip = json.loads(pj.group(1)) if pj else {}
    check(ip.get("deadline_height") == by and ip.get("amount_sat") == AMOUNT,
          "held engine: the refusal's params name block %d and %d sat (%s)" % (by, AMOUNT, ip))
    check(hp.count(r"bundle-deadlines n=0") == 0, "held engine: B10 is not rewritten empty")
    hp.p.kill()
    hp.exit_code()
    ui_port = free_port()
    lk = member_proc("payee-locked", "payee", ("--test-key-store", store, "--test-stay-locked"),
                     ui=("--interface-port", str(ui_port)))
    got = lk.wait_for(r"lwatch-deadlines n=(\d+) unlock_by=(\d+)", timeout=30)
    check(got is not None and got.groups() == ("1", str(by)),
          "restarted locked: the watcher reads B10, one entry, unlock_by %d (%s)" % (by, got.groups() if got else None))
    check(lk.count(r"wallet state=unlocked") == 0, "the payee stays locked")
    check(lk.count(r"lwatch-deadlines refused") == 0 and lk.count(r"bundle=bundle_damaged") == 0,
          "the bundle and its list read")
    st = locked_status(ui_port)
    w = (st or {}).get("watching") or {}
    hd = w.get("headline") or {}
    ub = w.get("unlock_by") or {}
    check(hd.get("code") == "payment_secret_released" and hd.get("tier") == "at_risk",
          "the locked headline: payment_secret_released, at_risk (%s)" % hd)
    check(ub.get("height") == by, "the locked status serves watching.unlock_by.height = %d (%s)" % (by, ub))
    check(lk.count(r"unlock-needed") == 0, "no unlock-needed line before unlock_by - WAKE_LEAD (no tip near it)")

    # 5. version_mismatch over this folder: nothing the journal feeds is written; the keys drop; the locked
    # watcher runs from the bundle; status says why
    lk.stop()
    folder = os.path.join(work, "payee")
    before, jb = watch_files(folder, store), dump_journal(folder, exe)
    check("payee/watch.gzw" in before and "payee/watch.gzp" in before and len(before) >= 3,
          "5: the payee holds a watch bundle, a penalty file and a key store (%s)" % sorted(before))
    vm_port = free_port()
    vm = member_proc("payee-mismatch", "payee", ("--test-key-store", store, "--test-layout-skew", "smaller"),
                     ui=("--interface-port", str(vm_port)))
    m = vm.wait_for(r"start-version-mismatch record=0x[0-9a-f]{8} field=0 ", timeout=30)
    check(m is not None, "5: the start stops with version_mismatch")
    kd = vm.wait_for(r"version-mismatch keys-dropped wallet-unlocked=(\d) transport-key-zero=(\d)", timeout=10)
    check(kd is not None and kd.groups() == ("0", "1"), "5: the keys and the transport key are dropped (%s)"
          % (kd.groups() if kd else None,))
    # after the stop: the boot-time watcher (before the unlock) logs the same line. Kills js-no-watcher.
    at = vm.index_of(r"node-stopped-version incarnation=", timeout=10)
    got = vm.wait_for(r"lwatch-deadlines n=(\d+) unlock_by=(\d+)", start=(at or 0) + 1, timeout=20) \
        if at is not None else None
    check(got is not None and got.groups() == ("1", str(by)),
          "5: the locked watcher runs from the bundle: one entry, unlock_by %d (%s)" % (by, got.groups() if got else None))
    # Kills jw-journal-with-store.
    src = vm.wait_for(r"lwatch state=\S+ .* source=(\S+)", start=(at or 0) + 1, timeout=10) if at is not None else None
    check(src is not None and src.group(1) == "penalty_file" and vm.count(r"version-penalties") == 0,
          "5: with a key store the watcher runs from the penalty file, never from the journal (%s)"
          % (src.group(1) if src else None,))
    st = locked_status(vm_port) or {}
    doing = st.get("doing") or {}
    check(st.get("wallet") == "node_stopped" and doing.get("code") == "node_stopped" and
          (doing.get("params") or {}).get("reason") == "version_mismatch",
          "5: status: node_stopped, reason version_mismatch (%s, %s)" % (st.get("wallet"), doing))
    check(((st.get("watching") or {}).get("unlock_by") or {}).get("height") == by,
          "5: status serves the watcher's unlock_by %d" % by)
    # review A of #315, re-check 1, L7: an unlock with the right passphrase is refused, and nothing unlocks
    mark = vm.mark()
    us, uj = api_post(vm_port, "/session", {"passphrase": TEST_PASSPHRASE})
    check(us == 503 and (uj or {}).get("code") == "node_stopped" and
          ((uj or {}).get("params") or {}).get("reason") == "version_mismatch",
          "5: an unlock with the right passphrase: 503 node_stopped, version_mismatch (%s %s)" % (us, uj))
    time.sleep(1.0)
    check(vm.count(r"wallet state=unlocked", start=mark) == 0 and vm.find(r"lwatch stopped", start=mark)[0] is None,
          "5: nothing unlocks, and the watcher keeps running")
    check(vm.find(r"start-storage-corrupt|restore-marker|chan-resumed|bundle-written|pfile-append|pfile-merged|"
                  r"pfile state=|ready incarnation")[0] is None,
          "5: nothing resumed, no bundle or penalty-file write, never ready")
    code = vm.stop()
    check(code == EXIT_VERSION, "5: a stop exits %d (%s)" % (EXIT_VERSION, code))
    after, ja = watch_files(folder, store), dump_journal(folder, exe)
    # Kills js-scan-off: without the read-only pass the bundle, the penalty file and its record are written.
    check(after == before, "5: the bundle, the penalty file, the watcher's log and the key store byte for byte as "
          "before (changed: %s)" % sorted(k for k in set(before) | set(after) if before.get(k) != after.get(k)))
    check([e for e in ja if e[0] == "BTCH"] == [e for e in jb if e[0] == "BTCH"] and
          len([e for e in ja if e[0] == "INCN"]) == len([e for e in jb if e[0] == "INCN"]) + 1,
          "5: the journal gains one incarnation entry and no batch")

    # 6. (review A of #315, re-check 1, L8; review B, L-R1) Kills jw-headless-deadlines. Headless, a bundle with a
    # deadline and no penalty
    # entry: the watcher has something to watch, so the program stays up until the stop. A copy of the payee's
    # folder and key store, its penalty file removed (the start makes an empty one, as for a new channel).
    f6, s6 = os.path.join(work, "payee-nopen"), os.path.join(work, "payee-nopen-keystore")
    shutil.copytree(folder, f6)
    shutil.copytree(store, s6)
    os.remove(os.path.join(f6, "watch.gzp"))
    hl = member_proc("payee-headless", "payee-nopen", ("--test-key-store", s6, "--test-layout-skew", "smaller"))
    check(hl.wait_for(r"start-version-mismatch record=0x[0-9a-f]{8} field=0 ", timeout=30) is not None,
          "6: the start stops with version_mismatch")
    at = hl.index_of(r"node-stopped-version incarnation=", timeout=10)
    lw = hl.wait_for(r"lwatch state=\S+ reason=\S+ channels=(\d+) entries=(\d+)", start=(at or 0) + 1, timeout=20) \
        if at is not None else None
    dl6 = hl.wait_for(r"lwatch-deadlines n=(\d+) unlock_by=(\d+)", start=(at or 0) + 1, timeout=20) \
        if at is not None else None
    check(lw is not None and lw.groups() == ("0", "0") and dl6 is not None and dl6.groups() == ("1", str(by)),
          "6: the watcher holds no penalty and the bundle's deadline, unlock_by %d (%s %s)"
          % (by, lw.groups() if lw else None, dl6.groups() if dl6 else None))
    time.sleep(2.0)
    check(hl.p.poll() is None, "6: headless, with the bundle's deadline to watch, the program stays up")
    code = hl.stop()
    check(code == EXIT_VERSION, "6: a stop exits %d (%s)" % (EXIT_VERSION, code))

    # 3. heights and local numbers only
    lines = [l for p in (pb, lk) for l in p.lines if "deadline" in l]
    check(not any(str(AMOUNT * 1000) in l or (" %d " % AMOUNT) in (l + " ") for l in lines),
          "no deadline line carries the amount")
    for p, who in ((hc, "host"), (pa, "payer")):
        check(p.count(r"node-error") == 0, "%s: no node-error line" % who)


if __name__ == "__main__":
    sys.exit(main())
