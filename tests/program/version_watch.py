#!/usr/bin/env python3
"""program_version_watch (spec/journal.md 5 step 7; local-api.md 4.7 step 3): a member stopped on
version_mismatch with NO key store, as every release build is, still runs the locked watcher, from the
penalties its journal holds (reviews A and B of #315, re-check 1: D-rev315a-3, L-R2). Built on tentative
owner decisions (2026-12-07); to be compared with the owner's final answers.

    python3 -I version_watch.py PATH_TO_GAZPACHO PATH_TO_GAZPACHO_TEST WORK_DIR

gazpacho-test makes the folder: a host and a member with no key store (so no penalty file and no watch
bundle, as in a release build), --no-chain, test commands. The member saves its snapshots as another build
would (--test-layout-skew tag) and uses a passphrase file without the test KDF floor, so the release binary
can open it. A channel opens; two update_fee rounds revoke the host's commitments 0 and 1, so the member's
journal holds two S3 records with their penalties (fields 2, 8 and 10).

  A. gazpacho-test, without the skew, headless, test commands, no chain port: version_mismatch; the keys
     drop; the journal's penalties are read (one channel, two entries, none missed), and the locked watcher
     runs from them (source=journal) while the process stays up: before this fix it said no_key_store and
     exited at once. The host's revoked commitment 0, reported spending the channel output, is answered with
     a penalty that spends that commitment and pays only the member's payout script; the host's latest
     commitment is answered with nothing. Its claim is not logged (no key store, no log). Nothing is
     written to the data folder but the incarnation entry; a stop exits 9.
  B. The RELEASE binary (gazpacho) on a copy of the same folder, against a local Esplora stub on loopback
     serving recorded signet headers, with its local interface: the passphrase over the API; then
     version_mismatch, the keys dropped, and the locked watcher running from the journal's penalties
     (watcher_locked, reason penalties_only: no exit, no unlock_by; source=journal), asking the chain server
     about the channel output. The stub then reports the channel output spent by the host's revoked
     commitment 0 (its bytes from the host's test log), and the release binary sends the penalty: the body of
     its POST /tx spends that commitment and pays only the member's payout script (reviews A and B of #319,
     L2). GET /status: node_stopped, reason version_mismatch, watching.state watcher_locked, reason and
     headline penalties_only (L1). An unlock with the right passphrase is refused 503 node_stopped /
     version_mismatch and nothing unlocks (review A of #315, re-check 1, L7). No file of the folder but the
     journal changes. A stop exits 9.
 B2. The same on another copy with one more S3 appended whose penalty field (10) does not read: one entry
     counted missed, and the watcher runs from the rest with reason penalty_file_short (some answers missing),
     in its log and in status.
 B3. Two S3s appended (reviews A and B of #319, M1), each refused and counted missed (missed=2,
     penalty_file_short): one (n 7) whose field 10 has the right length but whose penalties' prev_txid no
     longer match their own bytes, refused by the penalty file's own checks (penalty_check); and the last S3
     again, its penalties sound, with an unknown even field 24, another version's to read (even_field).

  H. The host (its snapshots also of another tag) started by this build: version_mismatch, and exactly as
     before this change: no locked watcher (nobody_locked, no_key_store), no penalty read from its journal,
     exit 9 at once with no interface; its message says nothing is watched (D-jstep1-11, an owner question).

Standard library only."""
import hashlib
import http.client
import http.server
import json
import os
import shutil
import struct
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import composite as C  # noqa: E402
import journal_sparse as JS  # noqa: E402
from gzp_harness import Checks, Proc, TEST_PASSPHRASE, cmd, dump_journal, free_port, kill_all, passphrase_file  # noqa: E402,E501

check = Checks()
FUND = 300000
EXIT_VERSION = 9   # program/gzp.h GZP_EXIT_VERSION
DATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "ports", "chain", "tests", "data")
SIGNET_GENESIS = "00000008819873e925422c1ff0f99f7cc9bbb232af63a077a480a3633bee1ef6"


def data(name):
    with open(os.path.join(DATA, name), "rb") as f:
        return f.read().strip().decode()


class Stub:
    """A local Esplora stub (plain HTTP on loopback, which the chain port allows): the recorded signet blocks
    329437 and 329438 (ports/chain/tests/data), and every path asked for kept."""

    def __init__(self):
        hashes = {h: data("block_hash_%d.txt" % h) for h in (329437, 329438)}
        headers = {hashes[h]: data("header_%d.txt" % h) for h in hashes}
        self.paths = []
        self.posts = []     # the bodies of POST /tx
        self.spend = None   # (outpoint txid, spender txid, spender hex), display order: the outpoint reported spent
        stub = self

        class H(http.server.BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def do_GET(self):
                stub.paths.append(self.path)
                body = None
                if self.path == "/blocks/tip/height":
                    body = "329438"
                elif self.path == "/block-height/0":
                    body = SIGNET_GENESIS
                elif self.path.startswith("/block-height/"):
                    body = hashes.get(int(self.path.rsplit("/", 1)[1]))
                elif self.path.startswith("/block/") and self.path.endswith("/header"):
                    body = headers.get(self.path[7:71])
                elif stub.spend and self.path == "/tx/%s/outspend/0" % stub.spend[0]:
                    # spent by the revoked commitment, not yet confirmed (no proof asked for)
                    body = json.dumps({"spent": True, "txid": stub.spend[1], "vin": 0,
                                       "status": {"confirmed": False}})
                elif stub.spend and self.path == "/tx/%s/hex" % stub.spend[1]:
                    body = stub.spend[2]
                if body is None:
                    self.send_response(404)
                    self.end_headers()
                    return
                b = body.encode()
                self.send_response(200)
                self.send_header("Content-Type", "text/plain")
                self.send_header("Content-Length", str(len(b)))
                self.end_headers()
                self.wfile.write(b)

            def do_POST(self):
                stub.paths.append("POST " + self.path)
                n = int(self.headers.get("Content-Length") or 0)
                if self.path == "/tx":
                    stub.posts.append(self.rfile.read(n).decode(errors="replace"))
                self.send_response(400)
                self.end_headers()

        self.srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()
        self.url = "http://127.0.0.1:%d" % self.srv.server_address[1]

    def stop(self):
        self.srv.shutdown()


def api(port, method, path, body=None):
    c = http.client.HTTPConnection("127.0.0.1", port, timeout=120)
    h = {"Host": "127.0.0.1:%d" % port, "Sec-Fetch-Site": "same-origin", "Sec-Fetch-Mode": "cors",
         "Sec-Fetch-Dest": "empty"}
    if method != "GET":
        h["Origin"] = "http://127.0.0.1:%d" % port
    data_ = json.dumps(body) if body is not None else None
    if data_:
        h["Content-Type"] = "application/json"
    c.request(method, "/api/v1" + path, data_, h)
    r = c.getresponse()
    raw = r.read()
    c.close()
    try:
        return r.status, (json.loads(raw) if raw else None)
    except ValueError:
        return r.status, None


def folder_files(folder):
    """sha256 of every file of a data folder but the journal (which gains the incarnation entry)."""
    out = {}
    for d, _dirs, names in os.walk(folder):
        for n in names:
            p = os.path.join(d, n)
            rel = os.path.relpath(p, folder)
            # what every start writes (storage 6.3 step 5: the start counter; the unlock's attempts file; the lock)
            if rel.startswith("journal") or rel in ("starts.gzs", "attempts.gza", "lock", "first-run.html"):
                continue
            # and, with the trace on (the development default, spec/diagnostics.md 3.2), the trace's own folder:
            # every run writes new segments and its run marker there (9.5, 9.6), never the wallet's state
            if rel.startswith("diag" + os.sep):
                continue
            with open(p, "rb") as fh:
                out[rel] = hashlib.sha256(fh.read()).hexdigest()
    return out


def main():
    rel, tst, work = (os.path.abspath(a) for a in sys.argv[1:4])
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    procs, stub = [], None
    try:
        stub = Stub()
        run(rel, tst, work, logs, procs, stub)
    finally:
        kill_all(procs)
        if stub:
            stub.stop()
    return check.result("version_watch", logs)


def run(rel, tst, work, logs, procs, stub):
    hfolder = os.path.join(work, "host")
    hc = Proc("host", [tst, "--data-dir", hfolder, "--role", "host", "--listen", "127.0.0.1:0", "--name", "hostvw",
                       "--no-chain", "--no-interface", "--test-commands", "--test-layout-skew", "tag"], logs, stdin=True)
    procs.append(hc)
    hk = hc.wait_for(r"host key=([0-9a-f]{66})")
    lp = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)")
    if not check(hk is not None and lp is not None, "the host starts"):
        return
    hkey, port = hk.group(1), lp.group(1)
    folder = os.path.join(work, "member")
    # no --test-kdf-floor: the release binary opens this wallet (the floor is the test build's alone)
    pw = ["--test-passphrase-file", passphrase_file()]

    def member(name, extra=(), path=folder):
        p = Proc(name, [tst, "--data-dir", path, "--role", "member", "--name", "membervw", "--no-chain",
                        "--no-interface", "--test-commands", "--reconnect-ms", "100",
                        "--connect", "%s@127.0.0.1:%s" % (hkey, port)] + pw + list(extra), logs, stdin=True)
        procs.append(p)
        return p

    mc = member("member", ("--test-layout-skew", "tag"))
    if not check(mc.wait_for(r"connected peer=", timeout=120) is not None, "the member (snapshots of another "
                 "layout tag, no key store) connects"):
        return

    scope, index, cc = bytes([0x41]) * 32, struct.pack(">I", 3), struct.pack(">I", 9)

    def keys(p, role):
        mark = p.mark()
        p.send(cmd(C.CH_KEYS, (12, scope), (14, index), (16, cc)))
        m = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark)
        return C.fields(m.group(1)) if m else None

    def bp(k):
        return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

    hkf, mkf = keys(hc, "host"), keys(mc, "member")
    if not check(hkf is not None and mkf is not None, "both sides give their channel keys"):
        return
    mkey = mc.wait_for(r"member key=([0-9a-f]{66})").group(1)
    mark = mc.mark()
    mc.send(cmd(C.SET_CONDITIONS, (12, struct.pack(">BHQIIIHBB", 0, 0, 0, C.FEE_CAP, 0, 0, 0, 0, 0)),
                (14, struct.pack(">I", 0))))
    check(mc.wait_for(r"command-result .*status=200", start=mark, timeout=10) is not None,
          "the member saves conditions with a fee cap")
    mm, hm = mc.mark(), hc.mark()
    mc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(hkey)), (14, scope), (16, index), (18, cc),
                (20, bytes.fromhex(hkf["factory"])), (22, bp(hkf)), (30, struct.pack(">Q", FUND))))
    mo = mc.wait_for(r"node-log chan-opened channel=(\w+) role=member funding=(\w+):0", start=mm, timeout=20)
    hc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(mkey)), (14, scope), (16, index), (18, cc),
                (20, bytes.fromhex(mkf["factory"])), (22, bp(mkf)), (24, bytes.fromhex(mkf["K"])),
                (26, bytes.fromhex(mkf["payout"])), (30, struct.pack(">Q", FUND))))
    if not check(mo is not None, "the channel opens"):
        return
    chan, funding = mo.group(1), mo.group(2)
    check(mc.wait_for(r"node-log chan-signed-other channel=%s n=0" % chan, start=mm, timeout=30) is not None,
          "commitment 0 completes")

    revoked = []
    raw0 = None
    for n, rate in ((0, 150), (1, 200)):
        # the host takes an update_fee only once its own commitment n is complete: waited for, not slept on
        # (reviews A and B of #319, L4: under ASan the host answered 409 before its chan-own n=0)
        ho = hc.wait_for(r"node-log chan-own channel=%s n=%d txid=" % (chan, n), start=hm, timeout=30)
        if not check(ho is not None, "the host's own commitment %d is complete" % n):
            return
        if n == 0:
            r0 = hc.wait_for(r"node-log chan-own-raw channel=%s n=0 hex=([0-9a-f]+)" % chan, start=hm, timeout=10)
            raw0 = r0.group(1) if r0 else None
        mm = mc.mark()
        hc.send(cmd(C.CH_FEE, (12, bytes.fromhex(chan)), (14, struct.pack(">I", rate))))
        rv = mc.wait_for(r"node-log chan-revoked channel=%s n=%d txid=(\w+) penalties=(\d+)" % (chan, n), start=mm,
                         timeout=30)
        if not check(rv is not None, "update_fee %d: the member holds the revocation of the host's commitment %d"
                     % (rate, n)):
            return
        revoked.append(rv.group(1))
        npen = int(rv.group(2))
    check(raw0 is not None and C.parse_tx(bytes.fromhex(raw0))[0] == revoked[0],
          "the host's commitment 0, as it would publish it, is the one the member revoked")
    lt = mc.wait_for(r"node-log chan-signed-other channel=%s n=2 txid=(\w+)" % chan, timeout=30)
    latest = lt.group(1) if lt else None
    check(latest is not None and latest not in revoked, "the host's commitment 2 is the latest, not revoked")
    check(not any(n.startswith("watch.") for n in os.listdir(folder)),
          "no key store: the member has no penalty file, watcher's log or watch bundle (as in a release build)")
    time.sleep(0.5)
    mc.stop()
    hc.stop()
    copy = os.path.join(work, "member-release")
    shutil.copytree(folder, copy)
    before, jb = folder_files(folder), dump_journal(folder, tst)
    s3 = [r for e in jb if e[0] == "BTCH" for r in e[3] if r[0] == 0x0005000c]
    check(len(s3) >= 2, "the member's journal holds the S3 records (%d)" % len(s3))

    # H. the host, stopped on version_mismatch, is unchanged (D-jstep1-11, an owner question): it has no locked
    # watcher, reads no penalty from its journal, and with no interface exits at once. Kills jw-host-reads-journal.
    hv = Proc("host-mismatch", [tst, "--data-dir", hfolder, "--role", "host", "--listen", "127.0.0.1:0", "--name",
                                "hostvw", "--no-chain", "--no-interface", "--test-commands"], logs, stdin=True)
    procs.append(hv)
    code = hv.exit_code(timeout=60)
    check(code == EXIT_VERSION and hv.find(r"start-version-mismatch")[0] is not None,
          "H: the host stops with version_mismatch and exits %d at once (%s)" % (EXIT_VERSION, code))
    at = hv.index_of(r"node-stopped-version incarnation=", timeout=5)
    lw = hv.find(r"lwatch state=(\S+) reason=(\S+)", start=(at or 0) + 1)[1] if at is not None else None
    check(lw is not None and lw.groups() == ("nobody_locked", "no_key_store") and hv.count(r"version-penalties") == 0,
          "H: the host watches nothing, as before: nobody_locked, no_key_store, no penalty read (%s)"
          % (lw.groups() if lw else None,))
    check(hv.count(r"A host has no locked watcher: nothing is watched") == 1, "H: and says so")

    # A. the test build, headless, no chain port, test commands
    a = member("member-mismatch")
    check(a.wait_for(r"start-version-mismatch record=0x[0-9a-f]{8} field=\d+ ", timeout=60) is not None,
          "A: the start stops with version_mismatch")
    kd = a.wait_for(r"version-mismatch keys-dropped wallet-unlocked=(\d) transport-key-zero=(\d)", timeout=10)
    check(kd is not None and kd.groups() == ("0", "1"), "A: the keys and the transport key are dropped")
    # These and the watcher's line below kill jw-penalties-not-read, jw-entry-dropped, jw-no-journal-watch and
    # jw-journal-ignored.
    vp = a.wait_for(r"version-penalties source=journal channels=(\d+) entries=(\d+) missed=(\d+)", timeout=10)
    check(vp is not None and vp.groups() == ("1", "2", "0"),
          "A: the journal's penalties are read before the keys drop: one channel, two entries, none missed (%s)"
          % (vp.groups() if vp else None,))
    at = a.index_of(r"node-stopped-version incarnation=", timeout=10)
    st = a.wait_for(r"lwatch state=(\S+) reason=(\S+) channels=(\d+) entries=(\d+) .* bundle=(\S+) take_out=\d "
                    r"source=(\S+)", start=(at or 0) + 1, timeout=10) if at is not None else None
    check(st is not None and st.groups() == ("nobody_locked", "no_chain", "1", "2", "no_bundle", "journal"),
          "A: the locked watcher runs from the journal's penalties (no chain port here: reason no_chain) (%s)"
          % (st.groups() if st else None,))
    time.sleep(1.0)
    check(a.p.poll() is None, "A: headless, with penalties to watch, the program stays up")
    a.send("tip 900000")
    a.wait_for(r"lwatch-test-tip height=900000", timeout=5)

    def spend(spender):
        mark = a.mark()
        a.send("chain-spend %s 0 %s" % (C.internal(funding), C.internal(spender)))
        a.wait_for(r"lwatch-test-chain-spend vout=0", start=mark, timeout=10)
        time.sleep(0.3)
        return mark

    mark = spend(latest)
    check(a.count(r"lwatch-penalty", start=mark) == 0, "A: the host's latest commitment: no penalty")
    mark = spend(revoked[0])
    pen = a.wait_for(r"lwatch-penalty target=0 txid=(\w+) spends=(\w+):(\d+) in=(\d+) out=(\d+) fee=(\d+) sent=(\d)",
                     start=mark, timeout=10)
    raw = a.wait_for(r"test-broadcast-raw len=\d+ hex=([0-9a-f]+)", start=mark, timeout=10)
    check(pen is not None and raw is not None and pen.group(2) == revoked[0] and pen.group(7) == "0",
          "A: the revoked commitment 0 is answered with its penalty (not sent: no chain port)")
    if pen and raw:
        txid, ins, outs, vsize = C.parse_tx(bytes.fromhex(raw.group(1)))
        vin, vout_v, fee = int(pen.group(4)), int(pen.group(5)), int(pen.group(6))
        check(txid == pen.group(1) and ins == [(revoked[0], int(pen.group(3)))],
              "A: the penalty spends the revoked commitment's output")
        check(outs == [(vout_v, bytes.fromhex(mkf["payout"]))] and vin == vout_v + fee and vout_v > 0,
              "A: it pays only the member's payout script: %d of %d sat" % (vout_v, vin))
    # the penalty ladder (#306, channel.md 10.3a): the stopped member sends every rung of the to_local's ladder
    # its journal holds for commitment 0, not one penalty. The rungs are read from S3 field 10 itself (each a
    # gz_ch_penalty_signed_t: target, htlc, txid[32] ...), so the check does not take the watcher's own count.
    ladder = []
    size = len(JS.tlv(s3[-1][1])[10]) // npen   # the last S3 (n 1) holds npen penalties
    for r in s3:
        f = JS.tlv(r[1])
        if 10 in f and struct.unpack(">Q", f[8])[0] == 0:
            ladder = [f[10][i:i + size][2:34][::-1].hex() for i in range(0, len(f[10]), size)
                      if f[10][i] == 0]
            break
    rx0 = r"lwatch-penalty target=0 txid=(\w+) spends=%s:" % revoked[0]
    end = time.time() + 10
    while time.time() < end and a.count(rx0, start=mark) < len(ladder):
        time.sleep(0.2)
    sent0 = []
    i = mark
    while True:
        i, m = a.find(rx0, start=i)
        if m is None:
            break
        sent0.append(m.group(1))
        i += 1
    check(len(ladder) > 1 and sorted(sent0) == sorted(ladder),
          "A: every rung of the to_local's ladder in the journal is sent, not one penalty (journal %d, sent %d)"
          % (len(ladder), len(sent0)))
    cl = a.wait_for(r"lwatch-claim written=(\d)", start=mark, timeout=10)
    check(cl is not None and cl.group(1) == "0", "A: no key store, no watcher's log: the claim is not written")
    code = a.stop()
    check(code == EXIT_VERSION, "A: a stop exits %d (%s)" % (EXIT_VERSION, code))
    after, ja = folder_files(folder), dump_journal(folder, tst)
    check(after == before, "A: no file of the data folder but the journal changed (changed: %s)"
          % sorted(k for k in set(before) | set(after) if before.get(k) != after.get(k)))
    check([e for e in ja if e[0] == "BTCH"] == [e for e in jb if e[0] == "BTCH"] and
          len([e for e in ja if e[0] == "INCN"]) == len([e for e in jb if e[0] == "INCN"]) + 1,
          "A: the journal gains one incarnation entry and no batch")

    # B. the release binary
    release_run(rel, work, logs, procs, stub, copy, hkey, port, funding, "B", 0,
                breach=(revoked[0], raw0, mkf["payout"]))

    # B2. an S3 whose penalty field does not read (field 10 one byte short), appended to another copy: counted
    # missed, and the watcher says penalty_file_short (some answers missing), running from what it holds. Kills
    # jw-missed-uncounted and jw-missed-no-reason.
    copy2 = os.path.join(work, "member-missed")
    shutil.copytree(folder, copy2)
    f = JS.tlv(s3[-1][1])
    f[10] = f[10][:-1]
    C.append_batch(os.path.join(copy2, "journal.standin"), [(0x0005000c, JS.enc_tlv(f))])
    release_run(rel, work, logs, procs, stub, copy2, hkey, port, funding, "B2", 1)

    # B3 (reviews A and B of #319, M1): two S3s appended, each refused for its own reason. Kills
    # jw-penalty-unchecked (penalty_check) and jw-even-field-read (even_field).
    f10 = JS.tlv(s3[-1][1])[10]
    size = len(f10) // npen
    check(npen >= 1 and size * npen == len(f10), "the S3's field 10 holds %d penalties of %d bytes" % (npen, size))

    # (one release run for both: each run is one full-strength key derivation, slow under the sanitizers)
    wrong = JS.tlv(s3[-1][1])   # n 7, the right length, but no penalty's prev_txid is what its bytes spend
    wrong[8] = struct.pack(">Q", 7)
    b = bytearray(wrong[10])
    for i in range(npen):
        for k in range(34, 66):   # gz_ch_penalty_signed_t: target, htlc, txid[32], prev_txid[32]
            b[i * size + k] ^= 0x5a
    wrong[10] = bytes(b)
    # the last S3 again, sound, with an unknown even field 24: only the even-field rule refuses it (without it,
    # the watcher takes it as the same entry loaded again: entries=3)
    even = JS.tlv(s3[-1][1])
    even[24] = b"\x01"
    c = os.path.join(work, "member-b3")
    shutil.copytree(folder, c)
    C.append_batch(os.path.join(c, "journal.standin"),
                   [(0x0005000c, JS.enc_tlv(wrong)), (0x0005000c, JS.enc_tlv(even))])
    release_run(rel, work, logs, procs, stub, c, hkey, port, funding, "B3", 2,
                refused=[("penalty_check", 0), ("even_field", 24)])


def release_run(rel, work, logs, procs, stub, copy, hkey, port, funding, tag, missed, breach=None, refused=None):
    """The release binary on `copy`, unlocked over its API: version_mismatch and the watcher from the journal.
    breach: (revoked commitment txid, its hex, the member's payout script) the stub reports spending the channel
    output, so the penalty must reach POST /tx. refused: (reason, field) of the one S3 refused."""
    reason = "penalty_file_short" if missed else "penalties_only"
    before = folder_files(copy)
    stub.spend = None
    del stub.posts[:]
    iport = free_port()
    env_rt = os.environ.get("XDG_RUNTIME_DIR")
    os.environ["XDG_RUNTIME_DIR"] = work
    try:
        # the host is stopped: nothing answers at --connect, and nothing is sent to it
        b = Proc("release-" + tag, [rel, "--data-dir", copy, "--role", "member", "--name", "membervw",
                                    "--connect", "%s@127.0.0.1:%s" % (hkey, port), "--chain-url", stub.url,
                                    "--chain-poll-ms", "500", "--interface-port", str(iport)], logs)
    finally:
        if env_rt is None:
            os.environ.pop("XDG_RUNTIME_DIR", None)
        else:
            os.environ["XDG_RUNTIME_DIR"] = env_rt
    procs.append(b)
    del stub.paths[:]
    check(b.wait_for(r"interface listening", timeout=60) is not None, "%s: the release member serves its interface, "
          "locked" % tag)
    for _ in range(5):   # one attempt a second (local-api.md 4.3): a 429 says when to try again
        s, j = api(iport, "POST", "/session", {"passphrase": TEST_PASSPHRASE})
        if s != 429:
            break
        time.sleep(((j or {}).get("params") or {}).get("retry_after_s", 1) + 0.5)
    check(s == 200, "%s: the passphrase over the local API (%s %s)" % (tag, s, j))
    check(b.wait_for(r"start-version-mismatch record=0x[0-9a-f]{8} field=\d+ ", timeout=120) is not None,
          "%s: the release build stops with version_mismatch" % tag)
    kd = b.wait_for(r"version-mismatch keys-dropped wallet-unlocked=(\d) transport-key-zero=(\d)", timeout=10)
    check(kd is not None and kd.groups() == ("0", "1"), "%s: the keys are dropped" % tag)
    vp = b.wait_for(r"version-penalties source=journal channels=(\d+) entries=(\d+) missed=(\d+)", timeout=10)
    check(vp is not None and vp.groups() == ("1", "2", str(missed)),
          "%s: the release build reads the journal's penalties: one channel, two entries, %d missed (%s)"
          % (tag, missed, vp.groups() if vp else None))
    if refused:
        got, at = [], 0
        while True:
            i, m = b.find(r"version-penalties-refused reason=(\S+) field=(\d+)", start=at)
            if m is None:
                break
            got.append((m.group(1), int(m.group(2))))
            at = i + 1
        check(got == refused, "%s: the appended S3s are refused, each for its reason: %s (%s)" % (tag, refused, got))
    at = b.index_of(r"node-stopped-version incarnation=", timeout=10)
    st = b.wait_for(r"lwatch state=(\S+) reason=(\S+) channels=(\d+) entries=(\d+) .* bundle=(\S+) take_out=\d "
                    r"source=(\S+)", start=(at or 0) + 1, timeout=10) if at is not None else None
    check(st is not None and st.groups() == ("watcher_locked", reason, "1", "2", "no_bundle", "journal"),
          "%s: the release build runs the locked watcher from the journal's penalties: watcher_locked, reason %s (%s)"
          % (tag, reason, st.groups() if st else None))
    check(b.wait_for(r"lwatch-watch-outpoint txid=%s vout=0" % C.internal(funding), start=(at or 0) + 1,
                     timeout=10) is not None, "%s: it watches the channel output" % tag)
    check(b.wait_for(r"chain-watch-channel txid=%s vout=0" % C.internal(funding), start=(at or 0) + 1,
                     timeout=10) is not None, "%s: as a channel's, for the chain guards" % tag)  # Kills cg-locked-flag.
    end = time.time() + 30
    while time.time() < end and not any(funding in p for p in stub.paths):
        time.sleep(0.2)
    check(any(funding in p for p in stub.paths),
          "%s: the release build asks the chain server about the channel output (%s)"
          % (tag, [p for p in stub.paths if "/tx/" in p][:3]))
    if breach:
        # the host publishes its revoked commitment 0: the release binary answers it with the penalty
        stub.spend = (funding, breach[0], breach[1])
        end = time.time() + 60
        while time.time() < end and not stub.posts:
            time.sleep(0.2)
        pen = b.find(r"lwatch-penalty target=0 txid=(\w+) spends=(\w+):(\d+) in=(\d+) out=(\d+) fee=(\d+)")[1]
        check(pen is not None and pen.group(2) == breach[0],
              "%s: the release binary answers the revoked commitment 0 (%s)" % (tag, pen.groups() if pen else None))
        sent = None
        for body in stub.posts:
            try:
                sent = C.parse_tx(bytes.fromhex(body.strip()))
            except (ValueError, IndexError):
                continue
            if pen and sent[0] == pen.group(1):
                break
            sent = None
        check(sent is not None and len(sent[1]) == 1 and sent[1][0][0] == breach[0],
              "%s: the penalty reaches the chain server (POST /tx) and spends the revoked commitment (%s)"
              % (tag, sent[1] if sent else [p[:80] for p in stub.posts][:2]))
        check(sent is not None and pen is not None and
              sent[2] == [(int(pen.group(5)), bytes.fromhex(breach[2]))] and int(pen.group(5)) > 0,
              "%s: it pays only the member's payout script (%s)" % (tag, sent[2] if sent else None))
        stub.spend = None
    s, j = api(iport, "GET", "/status")
    j = j or {}
    doing, watching = j.get("doing") or {}, j.get("watching") or {}
    check(s == 200 and j.get("wallet") == "node_stopped" and (doing.get("params") or {}).get("reason") ==
          "version_mismatch", "%s: status: node_stopped, reason version_mismatch (%s %s)" % (tag, j.get("wallet"), doing))
    # watching.reason, the first that applies (local-api.md 4.7): penalty_file_short, else chain_in_doubt (one
    # chain server is one source, 11.2)
    # penalties_only before chain_in_doubt: what the watcher cannot do whatever the chain view (#319, L1)
    # Kills jw-penalties-only-unsaid (the reason) and jw-headline-penalties-only (the headline).
    sreason = "penalty_file_short" if missed else "penalties_only"
    check(watching.get("state") == "watcher_locked" and watching.get("reason") == sreason,
          "%s: status: watching.state watcher_locked, reason %s (%s)" % (tag, sreason, watching))
    hl = (watching.get("headline") or {}).get("code")
    check(hl == sreason, "%s: status: the headline is %s, never nothing_needs_you (%s)" % (tag, sreason, hl))
    mark = b.mark()
    time.sleep(1.5)   # past the one-a-second window, so the answer is the refusal itself
    s, j = api(iport, "POST", "/session", {"passphrase": TEST_PASSPHRASE})
    # Kills jw-unlock-taken and jw-unlock-answer-lost (each answers 200).
    check(s == 503 and (j or {}).get("code") == "node_stopped" and
          ((j or {}).get("params") or {}).get("reason") == "version_mismatch",
          "%s: an unlock with the right passphrase is refused: 503 node_stopped, version_mismatch (%s %s)"
          % (tag, s, j))
    time.sleep(1.0)
    check(b.count(r"wallet state=unlocked", start=mark) == 0 and b.find(r"lwatch stopped", start=mark)[0] is None,
          "%s: nothing unlocks, and the watcher keeps running" % tag)
    s, j = api(iport, "GET", "/status")
    check(s == 200 and (j or {}).get("wallet") == "node_stopped",
          "%s: still node_stopped (%s)" % (tag, (j or {}).get("wallet")))
    code = b.stop()
    check(code == EXIT_VERSION, "%s: a stop exits %d (%s)" % (tag, EXIT_VERSION, code))
    after = folder_files(copy)
    check(after == before, "%s: no file of the data folder but the journal changed (changed: %s)"
          % (tag, sorted(k for k in set(before) | set(after) if before.get(k) != after.get(k))))

if __name__ == "__main__":
    sys.exit(main())
