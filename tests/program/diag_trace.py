#!/usr/bin/env python3
"""The diagnostic trace on a multi-process run (spec/diagnostics.md 6.5, DG-T1
and DG-T2 in part, DG-T5 in part).

    python3 -I diag_trace.py PATH_TO_GAZPACHO_TEST WORK_DIR

A host and two members, each a separate gazpacho-test process with its own
data folder, exchange test pings over the lobby transport on loopback, with
the diagnostic mode on (the build default, or --diagnostics=on). Member 2 is
killed (SIGKILL) and restarted mid-run. Then every process is stopped, and
each folder's journal (read back by --test-dump-journal, the journal's own
reader) and trace (--test-diag-dump: decrypted with the passphrase and
validated) are compared:

  1. every batch in the journal file is exactly one journal.batch stored in
     the trace, with the same incarnation, sequence, record count and types;
     every journal.batch stored is in the file;
  2. every engine.action has at most one runner.carry or runner.drop; every
     carry names an engine.action; no fifo_mismatch; an action never carried
     belongs to a step whose runner.submit held actions or did not end ok,
     at most as many as it held (the rest were still held at the stop or the
     kill); and a send held behind a save is carried after its journal.confirm;
  3. every engine.step_begin has exactly one engine.step_end naming it;
  4. no seq repeats within a run, every cause and corr names an entry of
     the same run, and nothing was dropped;
  5. the trace holds program.start, program.unlock and program.stop for the
     cleanly stopped runs;
  6. no public key, no passphrase and no ping payload appears in the
     decrypted trace or in the raw bytes of diag/ (DG-T2 in part: the full
     secret scan needs --test-secrets-out);
  7. a run with --diagnostics=off creates no diag/ folder (DG-T5 in part);
  8. DG-T5 in part, the time limit: a run with --diagnostics=1h (its
     duration cut to a few seconds by --test-diag-limit-ms) ends tracing at
     the limit: diag.mode (off, time_limit) is the run's last entry, nothing
     after it (not even program.stop); and, started locked, GET
     /api/v1/status carries diagnostics {on, source command_line, until,
     state holding_until_unlock} until the limit (until in seconds), and
     diagnostics null after it;
  9. local-api 20.5: a run started with --diagnostics=off makes no diag/;
     PATCH /api/v1/settings/diagnostics on the local socket turns it on
     (until_restart: on, person, writing with the unlock's key) and off
     again; an unknown mode is refused; the run's trace goes from
     program.start and diag.mode (on, person) to diag.mode (off, person),
     with nothing after it and nothing from before it; while on, GET
     /api/v1/diagnostics/entries answers newest first, redacted by default
     (no dates), full on the socket, paged by its cursor and filtered by type
     and component; POST /api/v1/diagnostics/erase refuses a wrong echo and
     deletes nothing, then deletes every segment, the open one included, and
     only what came after it is read back; exports (DG-T13, DG-T19 in
     part): a redacted export is made in memory (no file appears in the data
     folder, the runtime folder or /tmp), a second one while one is ready is
     429 export_busy, the file is a gzip attachment served once, its manifest
     has a UTC date only, its entries no absolute time, raw identifier or
     size, one value one pseudonym within it and another across two; the
     chain lookup gives exactly the entries of a corr in seq order;
 10. DG-T22 in part: for the host's run, and for a further host run that
     restores from a backup (--test-restore-from: staging, the import and the
     restore mark), every call the two posix tables received while the trace
     ran (counted inside them, printed as "diag-posix") equals the file.op
     entries plus the counts in file.summary, per table and call; no file.op
     carries a path; the restore's calls are file.op entries of their own
     (the backup, the staged copy, the restore marker);
  9. DG-T1 for messages (B15): each process's transport frame log (the
     test build's "frame" lines, written at the transport's queue and
     decrypt points, below the hooks) against its trace: every frame out is
     exactly one digest of a net.send or one net.frame_own (out), every
     frame in exactly one digest of a net.recv or one net.frame_own (in),
     and back (multisets, per run; only the killed run may miss the entries
     its writer had not written); and between peers, every frame a process
     received from a peer is a frame that peer sent to it. Every delivered
     net.recv is the cause of the step it brought, and every net.send made
     by the engine reaches its runner.carry.
"""
import collections
import http.client
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import (TEST_PASSPHRASE, Checks, Proc, dump_journal, kill_all,  # noqa: E402
                         peer_id, unlock_args)

check = Checks()
JOIN = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "diag-join.py")
PINGS = 25
COMMON = ["--no-chain", "--no-interface", "--handshake-ms", "3000", "--recv-ms", "3000", "--send-ms", "3000",
          "--reconnect-ms", "100", "--max-per-address", "0", "--test-pings", str(PINGS), "--test-ping-ms", "40"]


def diag_dump(exe, folder):
    with open(os.path.join(folder, "identity")) as f:
        role, network = f.read().split()
    net = ["--test-regtest"] if network == "regtest" else ["--network", network]
    r = subprocess.run(unlock_args([exe, "--data-dir", folder, "--role", role] + net +
                                   ["--no-chain", "--test-diag-dump"]),
                       capture_output=True, text=True, timeout=120)
    entries, stats = [], {}
    for line in r.stdout.splitlines():
        if line.startswith("diag-entry "):
            entries.append(json.loads(line[len("diag-entry "):]))
        elif line.startswith("diag-stats "):
            stats = dict(w.split("=", 1) for w in line.split()[1:])
    return r.returncode, entries, stats


JCALLS = ["open", "close", "pread", "pwrite", "sync", "sync_dir", "truncate", "size", "lock", "link", "rename",
          "unlink", "pread_device", "random"]
SCALLS = ["open", "write", "read", "fsync", "ftruncate", "close", "rename", "unlink"]
FILE_CALLS = ["open", "close", "read", "pread", "write", "pwrite", "sync", "fsync", "sync_dir", "truncate",
              "ftruncate", "size", "lock", "link", "rename", "unlink", "pread_device", "random"]


def free_port():
    import socket
    so = socket.socket()
    so.bind(("127.0.0.1", 0))
    port = so.getsockname()[1]
    so.close()
    return port


def get_status(port):
    try:
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
        c.request("GET", "/api/v1/status", None, {"Host": "127.0.0.1:%d" % port, "Sec-Fetch-Site": "same-origin",
                                                 "Sec-Fetch-Mode": "cors", "Sec-Fetch-Dest": "empty"})
        r = c.getresponse()
        body = r.read()
        c.close()
        return json.loads(body) if r.status == 200 else {"http_status": r.status}
    except (OSError, ValueError) as e:
        return {"error": str(e)}


class UnixHTTP(http.client.HTTPConnection):
    def __init__(self, path):
        super().__init__("localhost", timeout=10)
        self.unix_path = path

    def connect(self):
        import socket
        self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.sock.settimeout(10)
        self.sock.connect(self.unix_path)


def socket_call(folder, runtime, method, path, body=None):
    """A call on the local socket with the socket token (local-api 4.6)."""
    import glob
    toks = glob.glob(os.path.join(runtime, "gazpacho-*", "socket.token"))
    if len(toks) != 1:
        return 0, {"error": "token files: %d" % len(toks)}
    with open(toks[0]) as f:
        tok = f.read().strip()
    h = {"Host": "localhost", "Authorization": "Bearer " + tok}
    data = None
    if body is not None:
        data = json.dumps(body)
        h["Content-Type"] = "application/json"
    try:
        c = UnixHTTP(os.path.join(folder, "interface.sock"))
        c.request(method, "/api/v1" + path, data, h)
        r = c.getresponse()
        b = r.read()
        c.close()
        return r.status, json.loads(b) if b else {}
    except (OSError, ValueError) as e:
        return 0, {"error": str(e)}


def diag_cli(exe, folder, runtime, *args, passphrase=None):
    """See diag_cli_once. A call with the passphrase that meets the passphrase limiter's pacing
    (429 rate_limited, local-api 4.6) waits the time it names and is made once more."""
    rc, body = diag_cli_once(exe, folder, runtime, *args, passphrase=passphrase)
    if passphrase is not None and rc != 0 and body.get("code") == "rate_limited":
        time.sleep(float((body.get("params") or {}).get("retry_after_s") or 1) + 0.2)
        rc, body = diag_cli_once(exe, folder, runtime, *args, passphrase=passphrase)
    return rc, body


def diag_cli_once(exe, folder, runtime, *args, passphrase=None):
    """`gazpacho diag --data-dir FOLDER ...` (diagnostics 3.3): exit code and the JSON answer. With
    `passphrase`, it is given on a pipe (--passphrase-fd), never as an argument. The command runs in
    a session of its own, with no terminal to ask on."""
    env = dict(os.environ, XDG_RUNTIME_DIR=runtime)
    pre, fds, rfd = [], (), None
    if passphrase is not None:
        rfd, wfd = os.pipe()
        os.write(wfd, passphrase.encode())
        os.close(wfd)
        pre, fds = ["--passphrase-fd", str(rfd)], (rfd,)
    try:
        r = subprocess.run([exe, "diag", "--data-dir", folder] + pre + list(args), capture_output=True, text=True,
                           timeout=60, env=env, pass_fds=fds, start_new_session=True)
    finally:
        if rfd is not None:
            os.close(rfd)
    if r.returncode != 0:
        print("     diag %s -> %d: %s %s" % (" ".join(args[:2]), r.returncode, r.stderr.strip()[-300:],
                                          r.stdout.strip()[-300:]))
    try:
        body = json.loads(r.stdout) if r.stdout.strip() else {}
    except ValueError:
        body = {"unparsed": r.stdout}
    return r.returncode, body


def socket_raw(folder, runtime, path):
    """A GET on the local socket: (status, headers, raw body)."""
    import glob
    toks = glob.glob(os.path.join(runtime, "gazpacho-*", "socket.token"))
    if len(toks) != 1:
        return 0, {}, b""
    with open(toks[0]) as f:
        tok = f.read().strip()
    try:
        c = UnixHTTP(os.path.join(folder, "interface.sock"))
        c.request("GET", "/api/v1" + path, None, {"Host": "localhost", "Authorization": "Bearer " + tok})
        r = c.getresponse()
        b = r.read()
        hd = {k.lower(): v for k, v in r.getheaders()}
        c.close()
        return r.status, hd, b
    except OSError:
        return 0, {}, b""


def tree_files(*roots):
    out = set()
    for root in roots:
        for d, _, ns in os.walk(root):
            for n in ns:
                out.add(os.path.join(d, n))
    return out


def export_lines(raw):
    import gzip
    text = gzip.decompress(raw).decode()
    return [json.loads(x) for x in text.splitlines() if x]


def runs_in_order(entries):
    order = []
    for e in entries:
        if e["run"] not in order:
            order.append(e["run"])
    return order


def posix_counts(proc):
    m = proc.find(r"diag-posix journal=([0-9,]+) storage=([0-9,]+)")[1]
    if not m:
        return None
    return (dict(zip(JCALLS, map(int, m.group(1).split(",")))),
            dict(zip(SCALLS, map(int, m.group(2).split(",")))))


FRAME_RX = re.compile(r"frame dir=(out|in) peer=([0-9a-f]{16}) type=(\d+) len=(\d+) digest=([0-9a-f]{16})")


def frame_log(proc):
    """(dir, peer, type, digest) per frame the process's transport logged."""
    out = []
    for line in list(proc.lines):
        m = FRAME_RX.search(line)
        if m:
            out.append((m.group(1), m.group(2), int(m.group(3)), m.group(5)))
    return out


def trace_frames(entries, run):
    """(dir, peer, digest) per message the run's trace names."""
    out = []
    for e in entries:
        if e["run"] != run:
            continue
        if e["type"] == "net.send":
            out += [("out", e.get("peer"), d) for d in e.get("frame_digests", [])]
        elif e["type"] == "net.recv":
            out += [("in", e.get("peer"), d) for d in e.get("frame_digests", [])]
        elif e["type"] == "net.frame_own":
            out.append((e["dir"], e.get("peer"), e["msg_digest"]))
    return out


def check_frames(name, entries, run, proc, killed=False):
    """B15: the frame log against the trace, both ways, for one run."""
    log = collections.Counter((d, g) for d, _, _, g in frame_log(proc))
    tr = collections.Counter((d, g) for d, _, g in trace_frames(entries, run))
    check(sum(log.values()) > 0, "%s: the transport logged frames (%d)" % (name, sum(log.values())))
    extra = tr - log
    missing = log - tr
    check(not extra, "%s: every message in the trace is a frame of the transport's log (%s)" %
          (name, list(extra.items())[:3]))
    if killed:
        # Only the tail its writer had not written: per direction, in the
        # log's order (the order the entries are made in: a frame out is
        # traced as it is queued, a frame in when its event is taken, both in
        # log order), once a frame has no entry, no later frame has one.
        for want in ("out", "in"):
            left = collections.Counter(tr)
            gap, late = False, 0
            for d, _, _, g in frame_log(proc):
                if d != want:
                    continue
                if left[(d, g)] > 0:
                    left[(d, g)] -= 1
                    late += gap
                else:
                    gap = True
            check(late == 0, "%s: the frames %s without an entry are the run's tail at the kill (%d missing in all, "
                  "%d after a gap)" % (name, want, sum(missing.values()), late))
    else:
        check(not missing, "%s: every frame of the transport's log is exactly one trace entry (%d missing; %s)" %
              (name, sum(missing.values()), sorted({(d, t) for d, _, t, g in frame_log(proc) if (d, g) in missing})[:6]))
    es = [e for e in entries if e["run"] == run]
    bys = {e["seq"]: e for e in es}
    own_types = collections.Counter(e["type"] for e in es if e["type"].startswith("net."))
    # A killed run may have written next to nothing: its frames are checked
    # above against the log; the counts below are for the runs that stopped.
    check(killed or (own_types["net.send"] > 0 and own_types["net.recv"] > 0 and own_types["net.frame_own"] > 0 and
                     own_types["net.link"] > 0),
          "%s: sends, receives, own frames and link events are traced (%s)" % (name, dict(own_types)))
    # A delivered message is a root, and the cause of the step it brought.
    delivered = {e["seq"] for e in es if e["type"] == "net.recv" and e["outcome"] == "delivered"}
    stepped = {e["cause"] for e in es if e["type"] == "engine.step_begin" and e.get("cause") in delivered}
    check((killed or len(delivered) > 0) and
          (len(stepped) == len(delivered) or (killed and len(delivered) - len(stepped) <= 1)),
          "%s: every delivered net.recv causes the step it brought (%d of %d)" % (name, len(stepped), len(delivered)))
    msg_steps = [e for e in es if e["type"] == "engine.step_begin" and e["event"] == "message_received"]
    check(all(bys.get(e.get("cause"), {}).get("type") == "net.recv" for e in msg_steps),
          "%s: every message step is caused by its net.recv (%d)" % (name, len(msg_steps)))
    # An engine send: net.send caused by the runner.carry of a send action.
    eng = [e for e in es if e["type"] == "net.send" and "cause" in e]
    check(all(bys.get(e["cause"], {}).get("type") == "runner.carry" and bys[e["cause"]]["kind"] == "send"
              for e in eng), "%s: every net.send with a cause is caused by a send's runner.carry (%d)" %
          (name, len(eng)))
    no_peer = [e["seq"] for e in es if e["type"] in ("net.send", "net.recv", "net.frame_own") and "peer" not in e]
    check(not no_peer, "%s: every message entry names its peer (%s)" % (name, no_peer[:3]))


def check_between(a_name, a_proc_list, a_id, b_name, b_proc_list, b_id, slack):
    """Every frame b received from a is a frame a sent to b."""
    sent = collections.Counter(g for p in a_proc_list for d, peer, _, g in frame_log(p) if d == "out" and peer == b_id)
    got = collections.Counter(g for p in b_proc_list for d, peer, _, g in frame_log(p) if d == "in" and peer == a_id)
    check(sum(got.values()) > 0 and not (got - sent),
          "%s -> %s: every frame received is a frame sent (%d received, %s not sent)" %
          (a_name, b_name, sum(got.values()), list((got - sent).items())[:3]))
    check(sum((sent - got).values()) <= slack,
          "%s -> %s: every frame sent was received but those in flight at a stop or kill (%d, %d allowed)" %
          (a_name, b_name, sum((sent - got).values()), slack))


def check_files(name, entries, run, proc):
    """DG-T22: the trace's file entries against the posix tables' own counts."""
    want = posix_counts(proc)
    check(want is not None, "%s: the run printed its posix table counts" % name)
    if want is None:
        return []
    j = {c: 0 for c in JCALLS}
    st = {c: 0 for c in SCALLS}
    ops = [e for e in entries if e["run"] == run and e["type"] == "file.op"]
    sums = [e for e in entries if e["run"] == run and e["type"] == "file.summary"]
    unknown = []
    for e in ops:
        t = j if e["table"] == "journal" else st
        if e["call"] in t:
            t[e["call"]] += 1
        else:
            unknown.append((e["table"], e["call"]))
    for e in sums:
        for c, n in zip(e["calls"], e["counts"]):
            if FILE_CALLS[c] in j:
                j[FILE_CALLS[c]] += n
            else:
                unknown.append(("summary", FILE_CALLS[c]))
    check(not unknown, "%s: every file entry names a call of its table (%s)" % (name, unknown[:3]))
    check(j == want[0], "%s: journal table: the trace's calls equal the posix table's (trace %s, posix %s)" %
          (name, {k: v for k, v in j.items() if v}, {k: v for k, v in want[0].items() if v}))
    check(st == want[1], "%s: storage table: the trace's calls equal the posix table's (trace %s, posix %s)" %
          (name, {k: v for k, v in st.items() if v}, {k: v for k, v in want[1].items() if v}))
    check(sum(want[0].values()) > 0 and sum(want[1].values()) > 0,
          "%s: both tables were used (%d, %d calls)" % (name, sum(want[0].values()), sum(want[1].values())))
    paths = [e["seq"] for e in ops if any(isinstance(v, str) and "/" in v for v in e.values())]
    check(not paths, "%s: no file.op carries a path (%s)" % (name, paths[:3]))
    return ops


def check_api_requests(es, cp1, cp2):
    """B19 on the switch run: each answer written while the mode was on is one
    api.request; a call that reached the node is caused by the step its
    command brought, and no other call has a cause."""
    reqs = [e for e in es if e["type"] == "api.request"]
    bys = {e["seq"]: e for e in es}
    check(reqs and all(e["via"] == "socket" for e in reqs),
          "api.request: every answer on the socket is traced, via socket (%d)" % len(reqs))
    bad_mode = [e for e in reqs if e["route"] == "/api/v1/settings/diagnostics" and e["method"] == "PATCH" and
                e["status"] == 400]
    bad_comp = [e for e in reqs if e["route"] == "/api/v1/diagnostics/entries" and e["status"] == 400 and
                e.get("code") != "missing_field"]
    no_pass = [e for e in reqs if e["route"] == "/api/v1/diagnostics/entries" and e["status"] == 400 and
               e.get("code") == "missing_field"]
    check(all(e.get("code") not in (None, "other") for e in reqs if e["status"] >= 400) and
          all("code" not in e for e in reqs if e["status"] < 400),
          "api.request: every refusal has its code from the API's list, no success has one (%s)" %
          sorted({(e["status"], e.get("code")) for e in reqs}))
    check(len(bad_mode) == 1 and len(bad_comp) == 4 and len(no_pass) == 1,
          "api.request: the refused PATCH, the refused filters and the full read without the passphrase are "
          "one entry each, status 400 (%d, %d, %d)" % (len(bad_mode), len(bad_comp), len(no_pass)))
    pauses = [e for e in reqs if e["route"] == "/api/v1/pause"]
    check(cp1 == 200 and cp2 in (200, 409) and len(pauses) == 2 and [e["method"] for e in pauses] == ["PUT", "PUT"] and
          [e["status"] for e in pauses] == [cp1, cp2],
          "api.request: the two pause calls are two entries, PUT, with the statuses answered (%s %s %s)" %
          (cp1, cp2, [(e["method"], e["status"]) for e in pauses]))
    stepped = [e for e in pauses if "step" in e and e.get("cause") == e["step"] and
               bys.get(e["step"], {}).get("type") == "engine.step_begin" and
               bys[e["step"]].get("event") == "user_command"]
    check(len(stepped) == 2 and stepped[0]["step"] != stepped[1]["step"],
          "api.request: each pause is caused by its own user_command step (%s)" %
          [(e.get("step"), e.get("cause")) for e in pauses])
    # A mode PATCH answered 200 saves the choice through the node (diag_mode, local-api 20.5) first.
    modes = [e for e in reqs if e["route"] == "/api/v1/settings/diagnostics" and e["method"] == "PATCH" and
             e["status"] == 200]
    mode_stepped = [e for e in modes if "step" in e and e.get("cause") == e["step"] and
                    bys.get(e["step"], {}).get("type") == "engine.step_begin" and
                    bys[e["step"]].get("event") == "user_command"]
    check(modes and len(mode_stepped) == len(modes) and len({e["step"] for e in modes}) == len(modes),
          "api.request: each mode PATCH answered 200 is caused by its own user_command step (%s)" %
          [(e.get("step"), e.get("cause")) for e in modes])
    others = [e["route"] for e in reqs if e not in pauses and e not in modes and ("cause" in e or "step" in e)]
    check(not others, "api.request: a call that never reached the node has no step (%s)" % others)
    check(not any(e["type"] in ("chain.http", "chain.report") for e in es),
          "chain: a run with the chain off makes no chain.http or chain.report entries")
    check(all(e["outcome"] == "no_chain" for e in es if e["type"] in ("chain.watch", "chain.broadcast")),
          "chain: with the chain off, every watch and broadcast asked is traced as no_chain")


def compare(name, folder, exe, keys, clean_runs):
    code, entries, stats = diag_dump(exe, folder)
    check(code == 0 and entries, "%s: the trace reads back (%d entries)" % (name, len(entries)))
    check(stats.get("unreadable") == "0" and stats.get("invalid") == "0",
          "%s: no unreadable segment and no invalid entry (%s)" % (name, stats))
    journal = dump_journal(folder, exe)
    file_batches = {(e[1], e[2]): sorted(r[0] for r in e[3]) for e in journal if e[0] == "BTCH"}
    stored = {}
    dup = 0
    for e in entries:
        if e["type"] == "journal.batch" and e["outcome"] == "stored":
            k = (e["batch_incarnation"], e["batch_sequence"])
            dup += k in stored
            stored[k] = (e["records"], sorted(e["record_types"]))
    # A batch the killed run made durable before its writer's last frame was
    # written is in the file but not in the trace (7 item 5): only for the
    # killed member, and only at its kill.
    missing = [k for k in file_batches if k not in stored]
    extra = [k for k in stored if k not in file_batches]
    wrong = [k for k in stored if k in file_batches and
             (stored[k][0] != len(file_batches[k]) or stored[k][1] != file_batches[k])]
    check(dup == 0 and not extra and not wrong,
          "%s: every journal.batch stored is in the journal file once, same ids, count and types "
          "(%d batches; extra %s, wrong %s)" % (name, len(stored), extra[:3], wrong[:3]))
    # Only the killed run (m2, incarnation 1) may miss batches, and only its
    # last ones: those made durable after its writer's last frame.
    tail_ok = True
    if missing:
        incs = {k[0] for k in missing}
        inc = min(incs)
        last_stored = max([k[1] for k in stored if k[0] == inc] or [0])
        tail_ok = name == "m2" and incs == {1} and all(k[1] > last_stored for k in missing)
    check(tail_ok, "%s: every batch in the journal file is in the trace, but for the killed run's last ones "
          "(%d of %d missing: %s)" % (name, len(missing), len(file_batches), sorted(missing)[:4]))

    by_run = {}
    for e in entries:
        by_run.setdefault(e["run"], []).append(e)
    for run, es in by_run.items():
        seqs = [e["seq"] for e in es]
        check(len(seqs) == len(set(seqs)), "%s run %s: no seq repeats" % (name, run[:8]))
        have = set(seqs)
        bad = [e["seq"] for e in es if e["corr"] not in have or ("cause" in e and e["cause"] not in have)]
        check(not bad, "%s run %s: every cause and corr names an entry of the run (%s)" % (name, run[:8], bad[:5]))
        check(not any(e["type"] == "diag.dropped" for e in es), "%s run %s: nothing dropped" % (name, run[:8]))
        bys = {e["seq"]: e for e in es}
        begins = [e for e in es if e["type"] == "engine.step_begin"]
        ends = {}
        for e in es:
            if e["type"] == "engine.step_end":
                ends.setdefault(e["step"], []).append(e)
        # A killed run may end inside a step: at most its last step unfinished.
        open_steps = [b for b in begins if len(ends.get(b["seq"], [])) != 1]
        check(len(open_steps) <= 1 and all(len(v) == 1 for v in ends.values()),
              "%s run %s: every step_begin has exactly one step_end (%d steps)" % (name, run[:8], len(begins)))
        actions = {e["seq"]: e for e in es if e["type"] == "engine.action"}
        carried = {}
        mismatch = 0
        for e in es:
            if e["type"] in ("runner.carry", "runner.drop"):
                carried.setdefault(e["action"], []).append(e)
                if e["type"] == "runner.carry" and e["outcome"] == "fifo_mismatch":
                    mismatch += 1
        check(mismatch == 0, "%s run %s: no fifo_mismatch" % (name, run[:8]))
        check(all(a in actions for a in carried) and all(
            len([c for c in v if c["type"] == "runner.carry"]) == 1 for v in carried.values()),
            "%s run %s: every carry names an engine.action, once" % (name, run[:8]))
        # Uncarried actions, per step: within what its submit held.
        uncarried = {}
        for s, a in actions.items():
            if s not in carried:
                end = bys.get(a.get("cause"))
                uncarried.setdefault(end["step"] if end else None, []).append(a)
        submits = {e["step"]: e for e in es if e["type"] == "runner.submit"}
        over = []
        for step, acts in uncarried.items():
            sub = submits.get(step)
            if sub is None or (sub["outcome"] == "ok" and len(acts) > sub["held"]):
                over.append((step, len(acts)))
        check(len(over) <= 1, "%s run %s: every action is carried, dropped, or still held (%s)" %
              (name, run[:8], over[:3]))
        held_later = [c for v in carried.values() for c in v if c["type"] == "runner.carry" and "after" in c]
        check(all(c["after"] in bys and bys[c["after"]]["type"] == "journal.confirm" and c["after"] < c["seq"]
                  for c in held_later),
              "%s run %s: every held action is carried after the journal.confirm that released it (%d)" %
              (name, run[:8], len(held_later)))
        # A send's cause chain: carry -> action -> step_end -> step_begin.
        broken = 0
        for c in es:
            if c["type"] != "runner.carry" or c["kind"] != "send":
                continue
            a = bys.get(c["action"])
            end = bys.get(a["cause"]) if a else None
            begin = bys.get(end["cause"]) if end else None
            if not (a and end and end["type"] == "engine.step_end" and begin and
                    begin["type"] == "engine.step_begin" and end["step"] == begin["seq"]):
                broken += 1
        check(broken == 0, "%s run %s: every carried send reaches its step through its action" % (name, run[:8]))
    # B14: each start is one journal.start (its incarnation one the journal file holds), and the
    # start's scan is one file.summary caused by it.
    incs = {e[1] for e in journal if e[0] == "INCN"} | {e[1] for e in journal if e[0] == "BTCH"}
    jstarts = {(e["run"], e["seq"]): e for e in entries if e["type"] == "journal.start"}
    jruns = {e["run"] for e in jstarts.values()}
    ssum = [e for e in entries if e["type"] == "file.summary" and e["within_kind"] == "start"]
    # A run that never started the node (--check-chain, a dump) opens the journal but decides no start:
    # no journal.start, and its scan's summary has no cause.
    node_runs = {e["run"] for e in entries if e["type"] == "engine.step_begin"}
    ssum_bad = [e for e in ssum if e["run"] not in node_runs and "cause" in e]
    ssum = [e for e in ssum if e["run"] in node_runs]
    check(jstarts and jruns == node_runs and not ssum_bad and all(e["incarnation"] in incs for e in jstarts.values()) and
          all(e.get("start_rule") in ("found", "created", "missing", "setup_interrupted") for e in jstarts.values()),
          "%s: every run that started the node has its journal.start, each naming an incarnation of the journal file (%s)" %
          (name, [(e["incarnation"], e.get("start_rule"), e.get("restore_marker")) for e in jstarts.values()]))
    check(ssum and all((e["run"], e.get("cause")) in jstarts and e["within"] == e["cause"] for e in ssum),
          "%s: every start's scan is one file.summary caused by its journal.start (%d)" % (name, len(ssum)))
    types = [e["type"] for e in entries]
    check(types.count("program.start") >= 1 and types.count("program.unlock") >= 1,
          "%s: program.start and program.unlock are there" % name)
    check(types.count("program.stop") >= clean_runs,
          "%s: program.stop for each clean stop (%d)" % (name, types.count("program.stop")))
    check(types.count("journal.batch") > 0 and types.count("runner.carry") > 0 and
          types.count("journal.confirm") > 0 and types.count("journal.replay") > 0,
          "%s: batches, confirmations, carries and the start's replay are traced" % name)
    # DG-T2 in part.
    text = "\n".join(json.dumps(e) for e in entries)
    raw = b""
    for f in os.listdir(os.path.join(folder, "diag")):
        with open(os.path.join(folder, "diag", f), "rb") as fh:
            raw += fh.read()
    leaks = []
    for k in keys:
        b = bytes.fromhex(k)
        for i in range(0, len(b) - 7):
            w = b[i:i + 8]
            if w.hex() in text or w in raw:
                leaks.append(k[:8])
                break
    pw = TEST_PASSPHRASE.encode()
    if TEST_PASSPHRASE in text or pw in raw or pw.hex() in text:
        leaks.append("passphrase")
    if re.search(r'"ping', text):
        leaks.append("ping")
    check(not leaks, "%s: no key (any 8-byte window), passphrase or payload in the trace or diag/ (%s)" %
          (name, leaks))
    return entries


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    hdir, m1dir, m2dir, offdir = (os.path.join(work, n) for n in ("host", "m1", "m2", "off"))
    procs = []
    try:
        host = Proc("host", [exe, "--data-dir", hdir, "--role", "host", "--listen", "127.0.0.1:0",
                             "--name", "host", "--diagnostics=on"] + COMMON, logs)
        procs.append(host)
        k = host.wait_for(r"host key=([0-9a-f]{66})")
        hkey = k.group(1) if k else ""
        port = host.wait_for(r"listening address=127\.0\.0\.1:(\d+)")
        if not port:
            check(False, "the host listens")
            return check.result("diag_trace", logs)
        connect = ["--connect", "%s@127.0.0.1:%s" % (hkey, port.group(1))]
        m1 = Proc("m1", [exe, "--data-dir", m1dir, "--role", "member", "--name", "m1"] + connect + COMMON, logs)
        m2 = Proc("m2", [exe, "--data-dir", m2dir, "--role", "member", "--name", "m2",
                         "--test-ping-ms", "150"] + connect + COMMON, logs)
        procs += [m1, m2]
        keys = [hkey]
        for mp in (m1, m2):
            mm = mp.wait_for(r"member key=([0-9a-f]{66})")
            keys.append(mm.group(1) if mm else "")
        check(host.wait_for(r"connected peer=%s" % peer_id(keys[2])) is not None, "the members connect")
        time.sleep(1.0)
        m2.p.send_signal(signal.SIGKILL)
        m2.exit_code(10)
        m2b = Proc("m2b", [exe, "--data-dir", m2dir, "--role", "member", "--name", "m2"] + connect + COMMON, logs)
        procs.append(m2b)
        check(m2b.wait_for(r"ready incarnation=2") is not None, "member 2 restarts under incarnation 2")
        # Let the pings run out, then stop everyone cleanly.
        for p in (m1, m2b, host):
            p.wait_for(r"pings-done", timeout=8)
        time.sleep(1.5)
        for p in (m1, m2b, host):
            p.p.send_signal(signal.SIGTERM)
        for p in (m1, m2b, host):
            check(p.exit_code(20) == 0, "%s stops cleanly" % p.name)
        backup = os.path.join(work, "host-backup.gzj")
        shutil.copyfile(os.path.join(hdir, "journal.gzj"), backup)
        hentries = compare("host", hdir, exe, keys, 1)
        hrun = runs_in_order(hentries)
        # B15: messages against the transport's frame logs, and between peers.
        if hrun:
            check_frames("host", hentries, hrun[0], host)
        m1entries = diag_dump(exe, m1dir)[1]
        m1run = runs_in_order(m1entries)
        if m1run:
            check_frames("m1", m1entries, m1run[0], m1)
        m2entries = diag_dump(exe, m2dir)[1]
        m2runs = runs_in_order(m2entries)
        check(len(m2runs) == 2, "m2: the killed run and the restarted one (%d)" % len(m2runs))
        if len(m2runs) == 2:
            check_frames("m2 killed", m2entries, m2runs[0], m2, killed=True)
            check_frames("m2 restarted", m2entries, m2runs[1], m2b)
        hid, m1id, m2id = peer_id(keys[0]), peer_id(keys[1]), peer_id(keys[2])
        check_between("host", [host], hid, "m1", [m1], m1id, 6)
        check_between("m1", [m1], m1id, "host", [host], hid, 6)
        check_between("host", [host], hid, "m2", [m2, m2b], m2id, 40)
        check_between("m2", [m2, m2b], m2id, "host", [host], hid, 40)
        # DG-6: tools/diag-join.py joins the host's and m1's traces by digest, exactly as their
        # transport frame logs say the messages passed between them.
        jdir = os.path.join(work, "join")
        os.makedirs(jdir, exist_ok=True)
        for jn, je in (("host.jsonl", hentries), ("m1.jsonl", m1entries)):
            with open(os.path.join(jdir, jn), "w") as f:
                f.write("".join("diag-entry " + json.dumps(e) + "\n" for e in je))
        jr = subprocess.run([sys.executable, "-I", JOIN, "--json", os.path.join(jdir, "host.jsonl"),
                             os.path.join(jdir, "m1.jsonl")], capture_output=True, text=True, timeout=60)
        jo = json.loads(jr.stdout) if jr.returncode == 0 else {}
        want_pairs = (collections.Counter(g for d, peer, _, g in frame_log(host) if d == "out" and peer == m1id) &
                      collections.Counter(g for d, peer, _, g in frame_log(m1) if d == "in" and peer == hid)) + \
                     (collections.Counter(g for d, peer, _, g in frame_log(m1) if d == "out" and peer == hid) &
                      collections.Counter(g for d, peer, _, g in frame_log(host) if d == "in" and peer == m1id))
        got_pairs = collections.Counter(p["digest"] for p in jo.get("pairs", []))
        to_m2 = sum(1 for d, peer, _, g in frame_log(host) if d == "out" and peer == m2id)
        check(jr.returncode == 0 and sum(want_pairs.values()) > 0 and got_pairs == want_pairs and
              all(p["out"].split(" ")[0].split("#")[0] != p["in"].split(" ")[0].split("#")[0] for p in jo["pairs"]) and
              jo.get("unpaired_out", 0) >= to_m2 > 0,
              "diag-join: host and m1 joined by digest exactly as their frame logs say (%d pairs, want %d; "
              "%s unpaired out, at least the %d to m2; %s)" % (sum(got_pairs.values()), sum(want_pairs.values()),
                                                              jo.get("unpaired_out"), to_m2, jr.stderr.strip()[:200]))
        check(len(hrun) == 1, "host: one run so far")
        if hrun:
            check_files("host", hentries, hrun[0], host)
            check(any(e["type"] == "file.summary" and e["within_kind"] == "batch" for e in hentries),
                  "host: the appends' calls are counted in file.summary entries")

        # DG-T22: a restore from the backup, traced call by call.
        hr = Proc("host-restore", [exe, "--data-dir", hdir, "--role", "host", "--listen", "127.0.0.1:0",
                                   "--name", "host", "--diagnostics=on", "--test-restore-from", backup] + COMMON,
                  logs)
        procs.append(hr)
        check(hr.wait_for(r"start steps=\d+ restored=1") is not None, "host: the restored start")
        hr.wait_for(r"listening address")
        hr.p.send_signal(signal.SIGTERM)
        check(hr.exit_code(20) == 0, "the restored host stops cleanly")
        code, rentries, _ = diag_dump(exe, hdir)
        rruns = runs_in_order(rentries)
        check(code == 0 and len(rruns) == 2, "host: the restore run is a second run (%d)" % len(rruns))
        if len(rruns) == 2:
            rjs = [(e["incarnation"], e["start_rule"], e["restore_marker"]) for e in rentries
                   if e["run"] == rruns[1] and e["type"] == "journal.start"]
            check(len(rjs) == 1 and rjs[0][2] is True and rjs[0][0] >= 2,
                  "host restore: its journal.start names the restore marker and a later incarnation (%s)" % rjs)
            rops = check_files("host restore", rentries, rruns[1], hr)
            classes = {(e["call"], e["file"]) for e in rops}
            check(("open", "backup") in classes and ("pwrite", "backup_staged") in classes and
                  ("rename", "journal") in classes and ("sync", "backup_staged") in classes,
                  "host restore: staging the backup and the import are file.op entries (%s)" % sorted(classes)[:12])
            check(any(e["file"] == "restore_marker" for e in rops),
                  "host restore: the restore marker's calls are file.op entries")
        compare("m1", m1dir, exe, keys, 1)
        compare("m2", m2dir, exe, keys, 1)

        # DG-T5 in part: a timed on ends at its limit (an unlocked run).
        tdir = os.path.join(work, "timed")
        limit_ms = 6000
        tp = Proc("timed", [exe, "--data-dir", tdir, "--role", "host", "--listen", "127.0.0.1:0", "--name", "timed",
                            "--diagnostics=1h", "--test-diag-limit-ms", str(limit_ms)] + COMMON, logs)
        procs.append(tp)
        t_start = time.time()
        check(tp.wait_for(r"listening address") is not None, "the timed run starts")
        ended = tp.wait_for(r"Diagnostic mode is off: its time limit was reached", timeout=limit_ms / 1000.0 + 20)
        check(ended is not None and time.time() - t_start >= limit_ms / 1000.0 - 1.0,
              "timed: the mode ends at its limit (%.1f s after start)" % (time.time() - t_start))
        tp.p.send_signal(signal.SIGTERM)
        check(tp.exit_code(20) == 0, "the timed run stops cleanly")
        code, tentries, _ = diag_dump(exe, tdir)
        truns = runs_in_order(tentries)
        tes = [e for e in tentries if truns and e["run"] == truns[0]]
        modes = [e for e in tes if e["type"] == "diag.mode"]
        check(code == 0 and len(truns) == 1 and tes and tes[-1]["type"] == "diag.mode" and
              tes[-1]["mode"] == "off" and tes[-1]["why"] == "time_limit" and
              not any(e["type"] == "program.stop" for e in tes),
              "timed: diag.mode off/time_limit is the run's last entry, nothing after it (last %s)" %
              (tes[-1] if tes else None))
        check(modes and modes[0]["mode"] == "on" and modes[0].get("until_ms", 0) > int(t_start * 1000) and
              tes[-1]["mono_ms"] - modes[0]["mono_ms"] <= limit_ms and tes[-1]["mono_ms"] >= limit_ms - 100,
              "timed: it ended at the chosen duration, named by the first diag.mode's until (%s)" %
              (modes[0] if modes else None))

        # The banner field (3.4), in the locked shape: the timed folder, started
        # without the test unlock, waits locked; status answers without a session.
        iport = free_port()
        lp = subprocess.Popen([exe, "--data-dir", tdir, "--role", "host", "--listen", "127.0.0.1:0", "--name", "timed",
                               "--diagnostics=1h", "--test-diag-limit-ms", str(limit_ms), "--interface-port",
                               str(iport)] + [c for c in COMMON if c != "--no-interface"],
                              stdout=open(os.path.join(logs, "locked.log"), "w"), stderr=subprocess.STDOUT,
                              stdin=subprocess.DEVNULL,
                              env={k: v for k, v in os.environ.items() if k != "GZP_TEST_PASSPHRASE_FILE"})
        l_start = time.time()
        st1 = {}
        while time.time() - l_start < limit_ms / 1000.0 - 1.0:
            st1 = get_status(iport)
            if st1.get("diagnostics"):
                break
            time.sleep(0.2)
        d1 = st1.get("diagnostics")
        check(isinstance(d1, dict) and d1.get("on") is True and d1.get("source") == "command_line" and
              isinstance(d1.get("until"), int) and int(l_start) < d1["until"] <= int(l_start + limit_ms / 1000.0) + 2 and
              d1.get("state") == "holding_until_unlock",
              "locked: status carries diagnostics on, command_line, its until (seconds), holding_until_unlock (%s)" %
              (d1 or st1))
        time.sleep(limit_ms / 1000.0 + 2.0)
        st2 = get_status(iport)
        check("diagnostics" in st2 and st2["diagnostics"] is None and "http_status" not in st2 and "error" not in st2,
              "locked: diagnostics is null after the limit (%s)" % st2.get("diagnostics", "absent"))
        lp.send_signal(signal.SIGTERM)
        try:
            lp.wait(20)
        except subprocess.TimeoutExpired:
            lp.kill()

        # 20.5: the mode switched while running, on the local socket.
        sdir, runtime = os.path.join(work, "switch"), os.path.join(work, "runtime")
        os.makedirs(runtime, mode=0o700)
        saved_rt = os.environ.get("XDG_RUNTIME_DIR")
        os.environ["XDG_RUNTIME_DIR"] = runtime
        try:
            sp = Proc("switch", [exe, "--data-dir", sdir, "--role", "host", "--listen", "127.0.0.1:0", "--name", "sw",
                                 "--diagnostics=off", "--interface-port", str(free_port())] +
                      [c for c in COMMON if c != "--no-interface"], logs)
        finally:
            if saved_rt is None:
                del os.environ["XDG_RUNTIME_DIR"]
            else:
                os.environ["XDG_RUNTIME_DIR"] = saved_rt
        procs.append(sp)
        check(sp.wait_for(r"listening address") is not None, "switch: the run starts with the mode off")
        check(not os.path.exists(os.path.join(sdir, "diag")), "switch: off at start, no diag/ folder")
        code0, g0 = socket_call(sdir, runtime, "GET", "/settings/diagnostics")
        check(code0 == 200 and g0.get("on") is False and g0.get("source") is None and g0.get("state") == "off" and
              g0.get("build_default") in ("on", "off"),
              "switch: GET settings says off (%s %s)" % (code0, g0))
        ver = subprocess.run([exe, "--version"], capture_output=True, text=True, timeout=30)
        check(ver.returncode == 0 and ver.stdout.strip().endswith("diagnostics_default=%s" % g0.get("build_default")),
              "--version says the same build default as the settings (%r)" % ver.stdout.strip())
        code1, g1 = socket_call(sdir, runtime, "PATCH", "/settings/diagnostics", {"mode": "until_restart"})
        check(code1 == 200 and g1.get("on") is True and g1.get("source") == "person" and g1.get("until") is None and
              g1.get("state") in ("writing", "holding_until_unlock"),
              "switch: PATCH until_restart turns it on now (%s %s)" % (code1, g1))
        # The writer thread takes the unlock's key: writing within a moment.
        gw = {}
        for _ in range(30):
            _, gw = socket_call(sdir, runtime, "GET", "/settings/diagnostics")
            if gw.get("state") == "writing":
                break
            time.sleep(0.1)
        check(gw.get("state") == "writing" and gw.get("on") is True,
              "switch: writing with the key of the unlock made before it was on (%s)" % gw.get("state"))
        check(sp.wait_for(r"Diagnostic mode is on") is not None and os.path.isdir(os.path.join(sdir, "diag")),
              "switch: the writer started, diag/ made")
        # 20.5 reading: newest first, paged, filtered; redacted unless level=full.
        # The writer writes a frame within its flush time (1 s) once it has the key.
        ce, er, ents = 0, {}, []
        for _ in range(50):
            ce, er = socket_call(sdir, runtime, "GET", "/diagnostics/entries?limit=200")
            ents = er.get("entries") or []
            if len(ents) >= 2:
                break
            time.sleep(0.1)
        seqs = [e.get("seq") for e in ents]
        check(ce == 200 and er.get("level") == "redacted" and len(ents) >= 2 and seqs == sorted(seqs, reverse=True) and
              [e["type"] for e in ents][-2:] == ["diag.mode", "program.start"] and er.get("entries_invalid") == 0,
              "entries: redacted by default, newest first (%s %d entries, seqs %s)" % (ce, len(ents), seqs[:5]))
        check(all(e.get("t_ms", 0) < 10 ** 10 for e in ents),
              "entries: redacted wall times are relative, not dates (%s)" % [e.get("t_ms") for e in ents[:3]])
        # M1 of the quick read of #188 (diagnostics 3.3): on the socket the full trace needs the
        # passphrase; a read carries none, so it is refused, and the command line takes a full export.
        cf, ef = socket_call(sdir, runtime, "GET", "/diagnostics/entries?level=full&limit=200")
        check(cf == 400 and ef.get("code") == "missing_field" and ef.get("field") == "/passphrase" and
              "entries" not in ef, "entries: level=full on the socket is refused without the passphrase (%s %s)"
              % (cf, ef.get("code")))
        cfc, efc = socket_call(sdir, runtime, "GET", "/diagnostics/chains/1?level=full")
        check(cfc == 400 and efc.get("code") == "missing_field" and "entries" not in efc,
              "chain: level=full on the socket is refused without the passphrase (%s %s)" % (cfc, efc.get("code")))
        rfn, jfn = diag_cli(exe, sdir, runtime, "show", "--level", "full")
        check(rfn == 1 and not jfn.get("entries"),
              "diag show --level full with no terminal and no --passphrase-fd fails, nothing shown (%s)" % rfn)
        rfl, jfl = diag_cli(exe, sdir, runtime, "show", "--level", "full", "--limit", "200",
                            passphrase=TEST_PASSPHRASE)
        fents = jfl.get("entries") or []
        fpairs = [(e["run"], e["seq"]) for e in fents]
        check(rfl == 0 and jfl.get("level") == "full" and
              {(e["run"], e["seq"]) for e in ents} <= set(fpairs) and fpairs == sorted(fpairs, reverse=True) and
              all(e.get("t_ms", 0) > 10 ** 12 for e in fents),
              "diag show --level full with the passphrase: the same entries with their times, newest first "
              "(%s, %d entries)" % (rfl, len(fents)))
        # The writer keeps writing (each call here is an api.request): page between two listings that agree.
        for _ in range(10):
            _, l0 = socket_call(sdir, runtime, "GET", "/diagnostics/entries?limit=2")
            c1, e1 = socket_call(sdir, runtime, "GET", "/diagnostics/entries?limit=1")
            c2, e2 = socket_call(sdir, runtime, "GET", "/diagnostics/entries?limit=1&cursor=%s" % e1.get("next_cursor"))
            _, l1 = socket_call(sdir, runtime, "GET", "/diagnostics/entries?limit=2")
            top = [(e["run"], e["seq"]) for e in l0.get("entries", [])]
            if top == [(e["run"], e["seq"]) for e in l1.get("entries", [])]:
                break
            time.sleep(1.2)   # past the writer's flush time (1 s)
        check(c1 == 200 and c2 == 200 and len(e1.get("entries", [])) == 1 and e1.get("next_cursor") == "1" and
              len(e2.get("entries", [])) == 1 and len(top) == 2 and
              top == [(e1["entries"][0]["run"], e1["entries"][0]["seq"]), (e2["entries"][0]["run"], e2["entries"][0]["seq"])],
              "entries: paged by the cursor, one at a time, newest first (%s %s %s %s %s)" %
              (c1, c2, e1.get("next_cursor"), top, [(e.get("run"), e.get("seq"), e.get("type"))
                                                    for e in e1.get("entries", []) + e2.get("entries", [])]))
        ct, et = socket_call(sdir, runtime, "GET", "/diagnostics/entries?type=diag.mode&limit=200")
        check(ct == 200 and et.get("entries") and all(e["type"] == "diag.mode" for e in et["entries"]) and
              len(et["entries"]) == len([e for e in ents if e["type"] == "diag.mode"]),
              "entries: filtered by type (%d)" % len(et.get("entries") or []))
        cc, ec = socket_call(sdir, runtime, "GET", "/diagnostics/entries?component=program&limit=200")
        check(cc == 200 and ec.get("entries") and all(e["c"] == "program" for e in ec["entries"]),
              "entries: filtered by component")
        cu, _ = socket_call(sdir, runtime, "GET", "/diagnostics/entries?component=nothing")
        check(cu == 400, "entries: an unknown component is refused (%s)" % cu)
        # 20.5's other filters: the ids (the trace's number, alone or after its own prefix) and the time range
        bad = [socket_call(sdir, runtime, "GET", "/diagnostics/entries?" + q) for q in
               ("factory=x", "lobby=fac_3", "from=200&to=100")]
        check([c for c, _ in bad] == [400, 400, 400] and
              [b.get("error", {}).get("field", b.get("field")) for _, b in bad] == ["?factory", "?lobby", "?to"],
              "entries: a bad id, an id with another kind's prefix and from after to are refused, each named (%s)"
              % [(c, b) for c, b in bad])
        cfa, efa = socket_call(sdir, runtime, "GET", "/diagnostics/entries?factory=fac_99999&limit=200")
        cfu, efu = socket_call(sdir, runtime, "GET", "/diagnostics/entries?from=4000000000&limit=200")
        cto, eto = socket_call(sdir, runtime, "GET", "/diagnostics/entries?from=0&to=%d&limit=200" % int(time.time() + 60))
        check(cfa == 200 and efa.get("entries") == [] and cfu == 200 and efu.get("entries") == [] and
              cto == 200 and len(eto.get("entries") or []) >= min(200, len(ents)),
              "entries: an unknown factory and a future range match nothing; a range to now matches as many as no "
              "range (%s %s %s)" % (cfa, cfu, len(eto.get("entries") or [])))

        codeb, gb = socket_call(sdir, runtime, "PATCH", "/settings/diagnostics", {"mode": "sometimes"})
        check(codeb == 400 and gb.get("error", {}).get("code", gb.get("code")) == "bad_value",
              "switch: an unknown mode is refused (%s %s)" % (codeb, gb))
        # B19: a call that reaches the node (pause, a held call) and its answer.
        cp1, _ = socket_call(sdir, runtime, "PUT", "/pause", {"on": True})
        # The resume reaches the node too, which may answer it changed_elsewhere (no version given).
        cp2, _ = socket_call(sdir, runtime, "PUT", "/pause", {"on": False, "confirm": "resume"})
        time.sleep(0.5)
        code2, g2 = socket_call(sdir, runtime, "PATCH", "/settings/diagnostics", {"mode": "off"})
        check(code2 == 200 and g2.get("on") is False and g2.get("state") == "off",
              "switch: PATCH off turns it off now (%s %s)" % (code2, g2))
        sp.p.send_signal(signal.SIGTERM)
        check(sp.exit_code(20) == 0, "switch: stops cleanly")
        code, sentries, _ = diag_dump(exe, sdir)
        sruns = runs_in_order(sentries)
        ses = [e for e in sentries if sruns and e["run"] == sruns[0]]
        smodes = [(e["mode"], e["source"], e["why"]) for e in ses if e["type"] == "diag.mode"]
        check(code == 0 and len(sruns) == 1 and smodes == [("on", "person", "person"), ("off", "person", "person")] and
              ses[0]["type"] == "program.start" and ses[-1]["type"] == "diag.mode" and
              not any(e["type"] == "program.stop" for e in ses),
              "switch: the trace runs from program.start (on, person) to diag.mode (off, person), nothing after (%s)" %
              smodes)
        check(not any(e["type"] == "program.unlock" for e in ses),
              "switch: nothing from before it was turned on (no program.unlock) (%s)" %
              sorted({e["type"] for e in ses}))
        check_api_requests(ses, cp1, cp2)

        # 20.5 erase: a later run on the same folder, mode on, erases every
        # segment, its own open one included, and goes on in a new one.
        os.environ["XDG_RUNTIME_DIR"] = runtime
        try:
            ep = Proc("erase", [exe, "--data-dir", sdir, "--role", "host", "--listen", "127.0.0.1:0", "--name", "sw",
                                "--diagnostics=on", "--interface-port", str(free_port())] +
                      [c for c in COMMON if c != "--no-interface"], logs)
        finally:
            if saved_rt is None:
                del os.environ["XDG_RUNTIME_DIR"]
            else:
                os.environ["XDG_RUNTIME_DIR"] = saved_rt
        procs.append(ep)
        check(ep.wait_for(r"listening address") is not None, "erase: the run starts")
        time.sleep(1.0)
        # 20.5 / 12 exports (DG-T13, DG-T19) and the chain lookup, on a folder
        # that holds two runs: one value, one pseudonym within an export.
        tmp_before = {f for f in os.listdir("/tmp") if "diagnostics" in f or f.startswith("exp_")}
        files_before = tree_files(sdir, runtime)
        # The export's id filters: bad values refused by field; a factory with no entries
        # gives an empty export (the filter reached it), and nothing is kept either way.
        for body, field in (({"factory": "lob_1"}, "/filters/factory"), ({"lobby": -1}, "/filters/lobby"),
                            ({"channel": "ch_1"}, "/filters/channel"), ({"factory": "fac_"}, "/filters/factory"),
                            ({"factory": "99999999999999999999"}, "/filters/factory")):
            cbf, xbf = socket_call(sdir, runtime, "POST", "/diagnostics/exports",
                                   {"level": "redacted", "filters": body})
            check(cbf == 400 and xbf.get("code") == "bad_value" and xbf.get("field") == field,
                  "export: filters %s refused at %s (%s %s)" % (body, field, cbf, xbf))
        for fv in (999999, "fac_999999", "999999"):
            cfe, xfe = socket_call(sdir, runtime, "POST", "/diagnostics/exports",
                                   {"level": "redacted", "filters": {"factory": fv}})
            check(cfe == 409 and xfe.get("code") == "diagnostics_empty",
                  "export: a factory with no entries (%r) gives an empty export (%s %s)" % (fv, cfe, xfe))
        cx1, x1 = socket_call(sdir, runtime, "POST", "/diagnostics/exports", {"level": "redacted"})
        check(cx1 == 202 and str(x1.get("export_id", "")).startswith("exp_") and x1.get("state") == "ready",
              "export: a redacted export is made (%s %s)" % (cx1, x1))
        cb, xb = socket_call(sdir, runtime, "POST", "/diagnostics/exports", {"level": "redacted"})
        check(cb == 429 and xb.get("code") == "export_busy", "export: a second one while one is ready is "
              "429 export_busy (%s %s)" % (cb, xb))
        cfl, xfl = socket_call(sdir, runtime, "POST", "/diagnostics/exports", {"level": "full"})
        check(cfl in (409, 429), "export: full without confirm_level is refused (%s %s)" % (cfl, xfl))
        cfp, xfp = socket_call(sdir, runtime, "POST", "/diagnostics/exports", {"level": "full", "confirm_level": "full"})
        check(cfp == 400 and xfp.get("code") == "missing_field" and xfp.get("field") == "/passphrase",
              "export: full on the socket without the passphrase is refused (%s %s)" % (cfp, xfp.get("code")))
        cg, xg = socket_call(sdir, runtime, "GET", "/diagnostics/exports/%s" % x1.get("export_id"))
        check(cg == 200 and xg.get("state") == "ready" and xg.get("level") == "redacted" and xg.get("entries", 0) >= 2,
              "export: its state is ready, with its entries (%s %s)" % (cg, xg))
        cr, hr, raw1 = socket_raw(sdir, runtime, "/diagnostics/exports/%s/file" % x1.get("export_id"))
        check(cr == 200 and hr.get("content-type") == "application/gzip" and
              "attachment" in hr.get("content-disposition", "") and hr.get("cache-control") == "no-store",
              "export: the file is served as a gzip attachment, no-store (%s %s)" % (cr, hr.get("content-type")))
        cr2, _, _ = socket_raw(sdir, runtime, "/diagnostics/exports/%s/file" % x1.get("export_id"))
        check(cr2 == 404, "export: downloaded once, then gone (%s)" % cr2)
        check(tree_files(sdir, runtime) == files_before and
              {f for f in os.listdir("/tmp") if "diagnostics" in f or f.startswith("exp_")} == tmp_before,
              "export: no file appeared in the data folder, the runtime folder or /tmp")
        lines1 = export_lines(raw1) if cr == 200 else []
        # DG-6: a redacted export's digests are pseudonyms of that export: diag-join refuses it.
        rx_path = os.path.join(work, "join", "redacted.jsonl.gz")
        with open(rx_path, "wb") as f:
            f.write(raw1)
        jr2 = subprocess.run([sys.executable, "-I", JOIN, rx_path, os.path.join(work, "join", "m1.jsonl")],
                             capture_output=True, text=True, timeout=60)
        check(jr2.returncode == 1 and "redacted export" in jr2.stderr and not jr2.stdout,
              "diag-join: a redacted export is refused, nothing joined (%s %s)" % (jr2.returncode, jr2.stderr.strip()))
        man, ents1 = (lines1[0], lines1[1:]) if lines1 else ({}, [])
        check(man.get("manifest") == 1 and man.get("level") == "redacted" and
              re.fullmatch(r"\d{4}-\d{2}-\d{2}", str(man.get("date", ""))) and "from_ms" not in man and
              "to_ms" not in man and man.get("entries") == len(ents1),
              "export: the manifest has the UTC date only and the entry count (%s)" % man)
        st = man.get("settings", {})
        check(re.fullmatch(r"[0-9a-f]{12}(-dirty)?|unknown", str(man.get("commit"))) and
              man.get("build_type") in ("release", "debug") and man.get("network") == "signet" and
              man.get("role") == "host" and
              st == {"diagnostics": "on", "source": "command_line", "timed": False, "chain_servers": 0,
                     "interface": True} and
              not re.search(r"127\.0\.0\.1|http|/", json.dumps(man).replace("\\/", "")),
              "export: the manifest names the commit, build, network, role and the settings by counts and modes (%s)"
              % man)
        text1 = "\n".join(json.dumps(e) for e in ents1)
        absolute = [e["seq"] for e in ents1 if e.get("t_ms", 0) >= 10 ** 10]
        check(ents1 and not absolute and not re.search(r"[0-9a-f]{64}", text1) and
              not any("bytes" in e and e["type"] == "file.op" for e in ents1) and
              all(not str(e.get("data_folder_id", "digest:")).isalnum() for e in ents1),
              "export: no absolute time, no raw identifier, no size (%d entries; absolute %s)" %
              (len(ents1), absolute[:3]))
        p1 = {e["data_folder_id"] for e in ents1 if e["type"] == "program.start"}
        starts1 = [e for e in ents1 if e["type"] == "program.start"]
        check(len(starts1) >= 2 and len(p1) == 1 and next(iter(p1)).startswith("digest:"),
              "export: one value, one pseudonym within an export (%d starts, %s)" % (len(starts1), p1))
        cx2, x2 = socket_call(sdir, runtime, "POST", "/diagnostics/exports", {"level": "redacted"})
        cr3, _, raw2 = socket_raw(sdir, runtime, "/diagnostics/exports/%s/file" % x2.get("export_id"))
        p2 = {e["data_folder_id"] for e in export_lines(raw2)[1:] if e["type"] == "program.start"} \
            if cr3 == 200 else set()
        check(cx2 == 202 and len(p2) == 1 and p2 != p1,
              "export: another export gives the same value another pseudonym (%s %s)" % (p1, p2))
        # The chain lookup: exactly the entries with that corr, in seq order.
        cf3, ef3 = socket_call(sdir, runtime, "GET", "/diagnostics/entries?limit=200")
        fe = ef3.get("entries") or []
        corr_counts = collections.Counter((e["run"], e["corr"]) for e in fe)
        (crun, ccorr), cn = corr_counts.most_common(1)[0] if corr_counts else (("", 0), 0)
        cc, ch = socket_call(sdir, runtime, "GET", "/diagnostics/chains/%d?run=%s" % (ccorr, crun))
        want = sorted(e["seq"] for e in fe if e["run"] == crun and e["corr"] == ccorr)
        got = [e["seq"] for e in ch.get("entries", [])]
        check(cc == 200 and ch.get("run") == crun and ch.get("corr") == ccorr and got == want and
              all(e["corr"] == ccorr for e in ch.get("entries", [])) and "truncated" not in ch,
              "chain: exactly the entries of corr %s, in seq order (%d, want %d)" % (ccorr, len(got), len(want)))
        cn404, _ = socket_call(sdir, runtime, "GET", "/diagnostics/chains/999999999")
        check(cn404 == 404, "chain: an unknown corr is not_found (%s)" % cn404)
        before = [f for f in os.listdir(os.path.join(sdir, "diag")) if f.endswith(".gzt")]
        cx, ex = socket_call(sdir, runtime, "POST", "/diagnostics/erase", {"confirm": "erase"})
        check(cx == 409 and ex.get("code") == "confirm_mismatch", "erase: the wrong echo is refused (%s %s)" % (cx, ex))
        cxn, exn = socket_call(sdir, runtime, "POST", "/diagnostics/erase", {"confirm": "erase_diagnostics"})
        check(cxn == 400 and exn.get("code") == "missing_field" and exn.get("field") == "/passphrase",
              "erase: on the socket without the passphrase it is refused (%s %s)" % (cxn, exn.get("code")))
        cxw, exw = socket_call(sdir, runtime, "POST", "/diagnostics/erase",
                               {"confirm": "erase_diagnostics", "passphrase": TEST_PASSPHRASE + "x"})
        if cxw == 429 and exw.get("code") == "rate_limited":   # the limiter's pacing (4.6), as diag_cli waits
            time.sleep(float((exw.get("params") or {}).get("retry_after_s") or 1) + 0.2)
            cxw, exw = socket_call(sdir, runtime, "POST", "/diagnostics/erase",
                                   {"confirm": "erase_diagnostics", "passphrase": TEST_PASSPHRASE + "x"})
        check(cxw == 401 and exw.get("code") == "wrong_passphrase",
              "erase: with a wrong passphrase it is refused as a wrong passphrase (%s %s)" % (cxw, exw.get("code")))
        time.sleep(float((exw.get("params") or {}).get("retry_after_s", 1)) + 0.2)   # the one counter's delay (4.3)
        check(sorted(f for f in os.listdir(os.path.join(sdir, "diag")) if f.endswith(".gzt")) == sorted(before),
              "erase: nothing deleted by a refused call")
        # The command line (3.3) is a client of the same calls.
        rs, js = diag_cli(exe, sdir, runtime, "status")
        check(rs == 0 and js.get("on") is True and js.get("state") == "writing",
              "diag status: on and writing (%s %s)" % (rs, js))
        rw, jw = diag_cli(exe, sdir, runtime, "show", "--type", "program.start", "--level", "full",
                          passphrase=TEST_PASSPHRASE)
        check(rw == 0 and jw.get("level") == "full" and len(jw.get("entries") or []) >= 1 and
              all(e["type"] == "program.start" for e in jw["entries"]),
              "diag show: the run's program.start, filtered, level full (%s %s)" % (rw, jw.get("entries")))
        rr, jr = diag_cli(exe, sdir, runtime, "show", "--limit", "3")
        check(rr == 0 and jr.get("level") == "redacted" and 1 <= len(jr.get("entries") or []) <= 3,
              "diag show: redacted by default, limited (%s %d)" % (rr, len(jr.get("entries") or [])))
        rb, _ = diag_cli(exe, sdir, runtime, "on", "forever")
        rq, _ = diag_cli(exe, sdir, runtime, "show", "--type", "a&level=full")
        check(rb == 2 and rq == 2, "diag: an unknown duration and an odd filter are refused as usage (%s %s)" % (rb, rq))
        other = os.path.join(work, "cli-other")
        os.makedirs(other, exist_ok=True)
        rn, _ = diag_cli(exe, other, runtime, "status")
        check(rn == 1, "diag: a folder no program runs on has no token, a failure (%s)" % rn)
        check(sorted(f for f in os.listdir(os.path.join(sdir, "diag")) if f.endswith(".gzt")) == sorted(before),
              "diag: reading through the command line deleted nothing")
        # 3.3's filters, chain, export and --follow.
        rf, jf = diag_cli(exe, sdir, runtime, "show", "--level", "full", "--factory", "999999",
                          passphrase=TEST_PASSPHRASE)
        rt2, jt2 = diag_cli(exe, sdir, runtime, "show", "--level", "full", "--from", str(int(time.time()) + 3600),
                            passphrase=TEST_PASSPHRASE)
        rf2, jf2 = diag_cli(exe, sdir, runtime, "show", "--factory", "lob_1")
        rf3, _ = diag_cli(exe, sdir, runtime, "show", "--from", "1h")
        check(rf == 0 and jf.get("entries") == [] and rt2 == 0 and jt2.get("entries") == [] and
              rf2 == 1 and jf2.get("code") == "bad_value" and rf3 == 2,
              "diag show: the id and time filters reach the server; a bad id is its 400, a bad time a usage error "
              "(%s %s %s %s %s)" % (rf, rt2, rf2, jf2.get("code"), rf3))
        rc_, jc = diag_cli(exe, sdir, runtime, "chain", str(ccorr), "--run", crun, "--level", "full",
                           passphrase=TEST_PASSPHRASE)
        check(rc_ == 0 and [e["seq"] for e in jc.get("entries", [])] == want,
              "diag chain: the same entries as the socket's chain lookup (%s, %d)" % (rc_, len(jc.get("entries", []))))
        rcb, _ = diag_cli(exe, sdir, runtime, "chain", "12x")
        check(rcb == 2, "diag chain: a corr that is not a number is a usage error (%s)" % rcb)
        # Row 248 / row 415: the passphrase on every path of full and erase, the command line
        # included; it is asked for each call, never kept from an earlier one.
        rcn, jcn = diag_cli(exe, sdir, runtime, "chain", str(ccorr), "--run", crun, "--level", "full")
        check(rcn == 1 and not jcn.get("entries"),
              "diag chain --level full with no terminal and no --passphrase-fd fails, nothing shown (%s)" % rcn)
        outn = os.path.join(work, "cli-export-nopass.jsonl.gz")
        rxn, _ = diag_cli(exe, sdir, runtime, "export", "--level", "full", "--out", outn)
        check(rxn == 1 and not os.path.exists(outn),
              "diag export --level full with no terminal and no --passphrase-fd fails, no file (%s)" % rxn)
        rxw, jxw = diag_cli(exe, sdir, runtime, "export", "--level", "full", "--out", outn,
                            passphrase=TEST_PASSPHRASE + "x")
        check(rxw == 1 and jxw.get("code") == "wrong_passphrase" and not os.path.exists(outn),
              "diag export --level full with a wrong passphrase is refused as wrong, no file (%s %s)" %
              (rxw, jxw.get("code")))
        rsw, jsw = diag_cli(exe, sdir, runtime, "show", "--level", "full", passphrase=TEST_PASSPHRASE + "x")
        check(rsw == 1 and not jsw.get("entries") and jsw.get("code") == "wrong_passphrase",
              "diag show --level full with a wrong passphrase is refused as wrong, nothing shown (%s %s)" %
              (rsw, jsw.get("code")))
        outp = os.path.join(work, "cli-export.jsonl.gz")
        rx, jx = diag_cli(exe, sdir, runtime, "export", "--level", "redacted", "--out", outp)
        xl = []
        if os.path.exists(outp):
            with open(outp, "rb") as f:
                xraw = f.read()
            xl = export_lines(xraw)
        check(rx == 0 and jx.get("out") == "saved" and len(xl) > 1 and xl[0].get("level") == "redacted" and
              xl[0].get("entries") == len(xl) - 1 and (os.stat(outp).st_mode & 0o077) == 0,
              "diag export: the file written, gzip JSON lines, its manifest counting its entries, closed to others "
              "(%s %s, %d lines)" % (rx, jx, len(xl)))
        rx2, _ = diag_cli(exe, sdir, runtime, "export", "--level", "redacted", "--out", outp)
        with open(outp, "rb") as f:
            same = f.read() == xraw if xl else False
        rx3, jx3 = diag_cli(exe, sdir, runtime, "export", "--level", "redacted", "--out", outp + ".2")
        check(rx2 == 1 and same and rx3 == 0 and os.path.exists(outp + ".2"),
              "diag export: never over an existing file (it is unchanged), and no export left waiting by that "
              "refusal: the next one is made (%s %s %s)" % (rx2, rx3, jx3))
        outq = os.path.join(work, "cli-export-empty.gz")
        rx4, _ = diag_cli(exe, sdir, runtime, "export", "--level", "redacted", "--factory", "999999", "--out", outq)
        rx5, _ = diag_cli(exe, sdir, runtime, "export", "--level", "redacted", "--type", "x", "--out", outq)
        check(rx4 == 1 and rx5 == 2 and not os.path.exists(outq),
              "diag export: an empty export fails and leaves no file; --type is a usage error (%s %s)" % (rx4, rx5))
        rff, _ = diag_cli(exe, sdir, runtime, "show", "--follow", "--level", "full", passphrase=TEST_PASSPHRASE)
        check(rff == 2, "diag show --follow --level full is a usage error: following reads redacted entries (%s)" % rff)
        fp = subprocess.Popen([exe, "diag", "--data-dir", sdir, "show", "--follow", "--type",
                               "api.request"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                              env=dict(os.environ, XDG_RUNTIME_DIR=runtime))
        time.sleep(1.5)
        for _ in range(3):
            socket_call(sdir, runtime, "GET", "/settings/diagnostics")
        time.sleep(2.5)
        fp.send_signal(signal.SIGINT)
        try:
            fout, ferr = fp.communicate(timeout=10)
        except subprocess.TimeoutExpired:
            fp.kill()
            fout, ferr = fp.communicate()
        fe = []
        for line in fout.splitlines():
            try:
                fe.append(json.loads(line))
            except ValueError:
                fe = None
                break
        fseq = [(e["run"], e["seq"]) for e in fe or []]
        gets = [e for e in fe or [] if e.get("method") == "GET" and e.get("route") == "/api/v1/settings/diagnostics"]
        check(fp.returncode == 0 and fe and len(fseq) == len(set(fseq)) and
              all(a[1] < b[1] for a, b in zip(fseq, fseq[1:]) if a[0] == b[0]) and
              all(e["type"] == "api.request" for e in fe) and len(gets) >= 3,
              "diag show --follow: each entry once, oldest first, the three reads made while it ran among them, "
              "until interrupted (%s, %d entries, %d reads; %s)" % (fp.returncode, len(fe or []), len(gets),
                                                                  ferr.strip()[:200]))
        cyn, _ = diag_cli(exe, sdir, runtime, "erase")
        check(cyn == 1 and sorted(f for f in os.listdir(os.path.join(sdir, "diag")) if f.endswith(".gzt")) ==
              sorted(before), "diag erase with no terminal and no --passphrase-fd fails, nothing deleted (%s)" % cyn)
        cy, ey = diag_cli(exe, sdir, runtime, "erase", passphrase=TEST_PASSPHRASE)
        cy = 200 if cy == 0 else cy
        check(cy == 200 and ey.get("segments_deleted") == len(before) and len(before) >= 2 and
              ey.get("bytes_freed", 0) > 0,
              "erase: every segment deleted, the open one too (%s %s, %d before)" % (cy, ey, len(before)))
        time.sleep(1.0)
        ce2, er2 = socket_call(sdir, runtime, "GET", "/diagnostics/entries?limit=200")
        check(ce2 == 200 and not any(e["type"] in ("program.start", "program.unlock") for e in er2.get("entries", [])),
              "erase: nothing from before the erase is read back (%s)" %
              sorted({e["type"] for e in er2.get("entries", [])}))
        r1, j1 = diag_cli(exe, sdir, runtime, "on", "1h")
        check(r1 == 0 and j1.get("on") is True and j1.get("source") == "person" and abs((j1.get("until") or 0) - (time.time() + 3600)) <= 60,
              "diag on 1h: on for an hour (%s %s)" % (r1, j1))
        r0, j0 = diag_cli(exe, sdir, runtime, "off")
        check(r0 == 0 and j0.get("on") is False and j0.get("state") == "off", "diag off: off now (%s %s)" % (r0, j0))
        rt_, jt = diag_cli(exe, sdir, runtime, "on", "restart")
        check(rt_ == 0 and jt.get("on") is True and jt.get("until") is None, "diag on restart: on (%s %s)" % (rt_, jt))
        ep.p.send_signal(signal.SIGTERM)
        check(ep.exit_code(20) == 0, "erase: stops cleanly")
        code, xentries, _ = diag_dump(exe, sdir)
        xruns = runs_in_order(xentries)
        # The only program.start left is the one `diag on restart` wrote after
        # `diag off` (turning on writes one, as in the switch run above).
        xstarts = [i for i, e in enumerate(xentries) if e["type"] == "program.start"]
        xoff = [i for i, e in enumerate(xentries) if e["type"] == "diag.mode" and e.get("mode") == "off"]
        check(code == 0 and sruns and sruns[0] not in xruns and
              not any(e["type"] == "program.unlock" for e in xentries) and
              len(xstarts) == 1 and len(xoff) == 1 and xstarts[0] > xoff[0] and
              any(e["type"] == "program.stop" for e in xentries),
              "erase: after the stop, the trace holds only what came after the erase (runs %d, types %s)" %
              (len(xruns), sorted({e["type"] for e in xentries})))

        # --diagnostics=off: nothing is created.
        off = Proc("off", [exe, "--data-dir", offdir, "--role", "host", "--listen", "127.0.0.1:0",
                           "--name", "off", "--diagnostics=off"] + COMMON, logs)
        procs.append(off)
        check(off.wait_for(r"listening address") is not None, "the off run starts")
        off.p.send_signal(signal.SIGTERM)
        off.exit_code(20)
        check(not os.path.exists(os.path.join(offdir, "diag")), "with --diagnostics=off no diag/ folder is made")
    finally:
        kill_all(procs)
    return check.result("diag_trace", logs)


if __name__ == "__main__":
    sys.exit(main())
