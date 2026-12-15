#!/usr/bin/env python3
"""program_chan_index (SL2-B9 piece B9-4; docs/notes/d2-open.md 4.1, journal.md
9.2 channel_index, docs/notes/lobby-keys-check.md 6 P-1). Built on tentative
owner decisions (2026-12-07); to be compared with the owner's final answers.

A host and a member program (no chain, test commands), each with its own
journal and signer, as two processes over the transport.

  1. The member reserves a channel index for two lobbies' channels: c = 1 and
     c = 2, distinct, each in a channel_index record (role 2, state 1, the
     depth d) saved before any key of it is derived.
  2. The same (channel_id, round_id) again is the same channel: c = 1 again,
     no new record. The same channel_id under another round_id, lobby, key
     index, depth or (host) member position is refused as hostile, nothing
     saved.
  3. The signer derives a reserved c's keys only for its own lobby: keys of
     c = 1 for lobby A are given, for lobby B refused (409, no key line);
     c = 2's keys for lobby B differ from c = 1's.
  4. T5's last case: a c the signer already holds for another lobby (a test
     command's keys at c = 3 for lobby C, which the node's journal does not
     name) is refused by the signer when the allocator offers it for lobby D
     (chan-index-refused why=signer), nothing saved; the next reservation
     skips it: c = 4, never 3.
  5. The host reserves with its own allocator: its first c is 1 (role 1, the
     member's position in field 16).
  6. A channel opened by the test command at c = 7 on both sides; then both
     programs restart: the channel resumes (its c recorded again with the
     signer), and the next reservation is c = 8 on both, above every
     channel_index and channel_open record of the journal, the skipped and
     the reserved ones included.
  7. The journals: the member's channel_index records are exactly c = 1, 2,
     4 and 8, with the lobby, the round, the key index and state 1 each; the
     host's c = 1 and 8 with role 1 and the position.
  8. A second channel opened by the test command at lobby A's c = 1 (the
     reservation names channel X1): after both restart, each side refuses
     it at the start (chan-index-refused at=start) and does not resume it,
     while the channel at c = 7 resumes (RULE-NODE:IDX_RECORD_OWNER).
     It runs before 7's journal checks; it adds no channel_index record.

Usage: chan_index.py <gazpacho-test> <workdir>"""
import os
import shutil
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import composite as C  # noqa: E402
from gzp_harness import Checks, Proc, cmd, dump_journal, kill_all, peer_id  # noqa: E402

check = Checks()
CH_RESERVE = 0x7e96
REC_INDEX = 0x0005001c
u32 = lambda v: struct.pack(">I", v)  # noqa: E731


def lobby(b):
    return bytes([b]) * 32


def tlv_fields(b):
    out, i = {}, 0
    while i < len(b):
        t, i = bs(b, i)
        n, i = bs(b, i)
        out[t] = b[i:i + n]
        i += n
    return out


def bs(b, i):
    v = b[i]
    if v < 0xfd:
        return v, i + 1
    if v == 0xfd:
        return struct.unpack(">H", b[i + 1:i + 3])[0], i + 3
    if v == 0xfe:
        return struct.unpack(">I", b[i + 1:i + 5])[0], i + 5
    return struct.unpack(">Q", b[i + 1:i + 9])[0], i + 9


def reserve(p, scope, key_index, chan, rnd, extra=()):
    """(status, error, c from the line) of one CHP_CMD_RESERVE."""
    mark = p.mark()
    p.send(cmd(CH_RESERVE, (12, scope), (14, u32(key_index)), (16, chan), (18, rnd), *extra))
    r = p.wait_for(r"command-result .*status=(\d+)(?: error=(\w+))?", start=mark, timeout=15)
    line = p.find(r"node-log chan-index-(reserved|same|refused) c=(\d+) epoch=(\d+) scope=([0-9a-f]+)(?: why=(\w+))?",
                  start=mark)[1]
    return (int(r.group(1)) if r else None, r.group(2) if r else None,
            (line.group(1), int(line.group(2)), line.group(5)) if line else None)


def keys(p, role, scope, index, c):
    mark = p.mark()
    p.send(cmd(C.CH_KEYS, (12, scope), (14, u32(index)), (16, u32(c))))
    r = p.wait_for(r"command-result .*status=(\d+)(?: error=(\w+))?", start=mark, timeout=15)
    m = p.find(r"node-log (chan-keys role=%s .*)" % role, start=mark)[1]
    return (int(r.group(1)) if r else None, r.group(2) if r else None, C.fields(m.group(1)) if m else None)


def index_records(folder):
    recs = []
    for e in dump_journal(folder):
        if e[0] != "BTCH":
            continue
        for t, b in e[3]:
            if t == REC_INDEX:
                recs.append(tlv_fields(b))
    return recs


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
    return check.result("chan_index", logs)


def run(exe, work, logs, procs):
    def start_host():
        p = Proc("host", [exe, "--data-dir", os.path.join(work, "host"), "--role", "host", "--listen", "127.0.0.1:0",
                          "--name", "hostidx", "--no-chain", "--no-interface", "--test-commands"], logs, stdin=True)
        procs.append(p)
        return p

    hc = start_host()
    hkey = hc.wait_for(r"host key=([0-9a-f]{66})").group(1)
    port = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)").group(1)

    def start_member(name):
        p = Proc(name, [exe, "--data-dir", os.path.join(work, "member"), "--role", "member", "--name", "memberidx",
                        "--no-chain", "--no-interface", "--test-commands", "--reconnect-ms", "100",
                        "--connect", "%s@127.0.0.1:%s" % (hkey, port)], logs, stdin=True)
        procs.append(p)
        check(p.wait_for(r"connected peer=%s" % peer_id(hkey), timeout=20) is not None, "%s connects" % name)
        return p

    mc = start_member("member")
    mkey = mc.wait_for(r"member key=([0-9a-f]{66})").group(1)
    X1, X2, X3, X5 = (bytes([0xA0 + i]) * 32 for i in (1, 2, 3, 5))
    R1, R2, R3, R5, R9 = (bytes([0xE0 + i]) * 32 for i in (1, 2, 3, 5, 9))
    A, B, Cc, D, E, F = (lobby(b) for b in (0x41, 0x42, 0x43, 0x44, 0x45, 0x46))

    # 1. two lobbies' channels: c 1 and 2
    st1 = reserve(mc, A, 1, X1, R1, ((24, bytes([3])),))
    st2 = reserve(mc, B, 3, X2, R2, ((24, bytes([2])),))
    check(st1[0] == 200 and st1[2] == ("reserved", 1, None), "1: lobby A's channel reserves c = 1 (%s)" % (st1,))
    check(st2[0] == 200 and st2[2] == ("reserved", 2, None), "1: lobby B's channel reserves c = 2 (%s)" % (st2,))

    # 2. the same channel again: its c; another round on that channel: refused
    st = reserve(mc, A, 1, X1, R1, ((24, bytes([3])),))
    check(st[0] == 200 and st[2] == ("same", 1, None), "2: the same (channel_id, round_id) is the same c = 1 (%s)" % (st,))
    st = reserve(mc, A, 1, X1, R9)
    check(st[0] == 409 and st[1] == "hostile" and st[2] == ("refused", 1, "hostile"),
          "2: the same channel_id under another round_id is refused as hostile (%s)" % (st,))
    # rev270a L-3: the same (channel_id, round_id) is the same channel only with the same lobby, key index and depth
    for what, args in (("another lobby", (B, 1, X1, R1, ((24, bytes([3])),))),
                       ("another key index", (A, 2, X1, R1, ((24, bytes([3])),))),
                       ("another depth", (A, 1, X1, R1, ((24, bytes([4])),)))):
        st = reserve(mc, *args)
        check(st[0] == 409 and st[1] == "hostile" and st[2] == ("refused", 1, "hostile"),
              "2: the same (channel_id, round_id) under %s is refused as hostile (%s)" % (what, st))

    # 3. a reserved c's keys for its own lobby only
    sa, _, ka = keys(mc, "member", A, 1, 1)
    sb, eb, kb = keys(mc, "member", B, 3, 1)
    s2, _, k2 = keys(mc, "member", B, 3, 2)
    check(sa == 200 and ka is not None and ka["rev"] != "00" * 33, "3: c = 1's keys are given for lobby A")
    check(sb == 409 and eb == "chan_index_refused" and kb is None,
          "3: c = 1's keys are refused for lobby B (409 chan_index_refused, no key line)")
    check(s2 == 200 and k2 is not None and ka is not None and k2["rev"] != ka["rev"] and k2["del"] != ka["del"],
          "3: c = 2's keys for lobby B are its own, not c = 1's")

    # 4. the signer refuses a c it holds for another lobby; the allocator skips it
    s3, _, k3 = keys(mc, "member", Cc, 5, 3)
    check(s3 == 200 and k3 is not None, "4: a test command's keys at c = 3 for lobby C (no journal record)")
    st = reserve(mc, D, 7, X3, R3)
    check(st[0] == 409 and st[1] == "signer" and st[2] == ("refused", 3, "signer"),
          "4: c = 3 offered to lobby D is refused by the signer (chan-index-refused why=signer) (%s)" % (st,))
    st = reserve(mc, D, 7, X3, R3)
    check(st[0] == 200 and st[2] == ("reserved", 4, None), "4: the next reservation skips it: c = 4, never 3 (%s)" % (st,))

    # 5. the host's own allocator: c = 1, role 1, the member's position
    st = reserve(hc, A, 0, X1, R1, ((22, struct.pack(">H", 1)),))
    check(st[0] == 200 and st[2] == ("reserved", 1, None), "5: the host's first reservation is its own c = 1 (%s)" % (st,))
    st = reserve(hc, A, 0, X1, R1, ((22, struct.pack(">H", 2)),))
    check(st[0] == 409 and st[1] == "hostile" and st[2] == ("refused", 1, "hostile"),
          "5: the same channel under another member position is refused as hostile (%s)" % (st,))

    # 6. a channel at c = 7 on both sides, then both restart: the next c is 8
    mm = mc.mark()
    mc.send(cmd(C.SET_CONDITIONS, (12, struct.pack(">BHQIIIHBB", 0, 0, 0, C.FEE_CAP, 0, 0, 0, 0, 0)), (14, u32(0))))
    check(mc.wait_for(r"command-result .*status=200", start=mm, timeout=10) is not None, "6: the member saves a fee cap")
    sh, _, hk = keys(hc, "host", E, 11, 7)
    sm, _, mk = keys(mc, "member", E, 11, 7)
    if not (hk and mk):
        check(False, "6: both sides give c = 7's keys")
        return

    def bp(k):
        return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

    mm, hm = mc.mark(), hc.mark()
    mc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(hkey)), (14, E), (16, u32(11)), (18, u32(7)),
                (20, bytes.fromhex(hk["factory"])), (22, bp(hk))))
    mo = mc.wait_for(r"node-log chan-opened channel=(\w+) role=member funding=(\w+):0 amount=(\d+)", start=mm)
    hc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(mkey)), (14, E), (16, u32(11)), (18, u32(7)),
                (20, bytes.fromhex(mk["factory"])), (22, bp(mk)), (24, bytes.fromhex(mk["K"])),
                (26, bytes.fromhex(mk["payout"]))))
    ho = hc.wait_for(r"node-log chan-opened channel=(\w+) role=host funding=(\w+):0 amount=(\d+)", start=hm)
    check(mo is not None and ho is not None and mo.group(2) == ho.group(2) and mo.group(3) == ho.group(3),
          "6: the channel at c = 7 opens on both sides, the same funding outpoint and amount")
    if not (mo and ho):
        return
    chan = mo.group(1)
    check(hc.wait_for(r"node-log chan-own channel=%s n=0" % chan, start=hm, timeout=20) is not None and
          mc.wait_for(r"node-log chan-signed-other channel=%s n=0" % chan, start=mm, timeout=20) is not None,
          "6: commitment 0 completes on both sides")

    mc.stop()
    hc.stop()
    hc = start_host()
    hres = hc.wait_for(r"node-log chan-resumed channel=%s" % chan, timeout=20)
    # the host listens on a new port: the member is started against it
    port = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)").group(1)
    mc = start_member("member-2")
    mres = mc.wait_for(r"node-log chan-resumed channel=%s" % chan, timeout=20)
    check(hres is not None and mres is not None and mc.find(r"chan-index-refused")[1] is None and
          hc.find(r"chan-index-refused")[1] is None,
          "6: after the restart both sides resume the channel, its c recorded again, nothing refused")
    st = reserve(mc, F, 9, X5, R5, ((24, bytes([1])),))
    check(st[0] == 200 and st[2] == ("reserved", 8, None),
          "6: the member's next c is 8, above the journal's 1, 2, 4 and the channel's 7 (%s)" % (st,))
    st = reserve(hc, F, 12, X5, R5, ((22, struct.pack(">H", 2)),))
    check(st[0] == 200 and st[2] == ("reserved", 8, None),
          "6: the host's next c is 8, above its reservation 1 and its channel's 7 (%s)" % (st,))
    st = reserve(mc, A, 1, X1, R1, ((24, bytes([3])),))
    check(st[0] == 200 and st[2] == ("same", 1, None), "6: after the restart lobby A's channel still has c = 1 (%s)" % (st,))

    # 8. rev270a M-2 (RULE-NODE:IDX_RECORD_OWNER): a channel opened by the test command at c = 1 in lobby A,
    # whose reservation names channel X1, is another channel: at the next start its c is refused on both
    # sides (chan-index-refused at=start) and it is not resumed; the channel at c = 7 resumes
    sh1, _, hk1 = keys(hc, "host", A, 0, 1)
    sm1, _, mk1 = keys(mc, "member", A, 1, 1)
    check(sh1 == 200 and sm1 == 200 and hk1 is not None and mk1 is not None, "8: both sides give c = 1's keys for lobby A")
    if not (hk1 and mk1):
        return
    mm, hm = mc.mark(), hc.mark()
    mc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(hkey)), (14, A), (16, u32(1)), (18, u32(1)),
                (20, bytes.fromhex(hk1["factory"])), (22, bp(hk1))))
    mo1 = mc.wait_for(r"node-log chan-opened channel=(\w+) role=member funding=(\w+):0 amount=(\d+)", start=mm)
    hc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(mkey)), (14, A), (16, u32(0)), (18, u32(1)),
                (20, bytes.fromhex(mk1["factory"])), (22, bp(mk1)), (24, bytes.fromhex(mk1["K"])),
                (26, bytes.fromhex(mk1["payout"]))))
    ho1 = hc.wait_for(r"node-log chan-opened channel=(\w+) role=host funding=(\w+):0 amount=(\d+)", start=hm)
    check(mo1 is not None and ho1 is not None and mo1.group(1) != chan and mo1.group(2) == ho1.group(2),
          "8: a second channel opens at lobby A's c = 1 on both sides (the test command names no channel_id)")
    if not (mo1 and ho1):
        return
    chan1 = mo1.group(1)
    mc.stop()
    hc.stop()
    hc = start_host()
    hres = hc.wait_for(r"node-log chan-resumed channel=%s" % chan, timeout=20)
    port = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)").group(1)
    mc = start_member("member-3")
    mres = mc.wait_for(r"node-log chan-resumed channel=%s" % chan, timeout=20)
    for side, pr in (("member", mc), ("host", hc)):
        check(pr.wait_for(r"node-log chan-index-refused channel=%s .*at=start" % chan1, timeout=20) is not None and
              pr.find(r"node-log chan-resumed channel=%s" % chan1)[1] is None,
              "8: the %s refuses the channel at lobby A's c = 1 that its reservation does not name: not resumed" % side)
        check(pr.find(r"node-log chan-index-refused channel=%s" % chan)[1] is None,
              "8: the %s's channel at c = 7 is not refused" % side)
    check(hres is not None and mres is not None, "8: the channel at c = 7 resumes on both sides")
    st = reserve(mc, A, 1, X1, R1, ((24, bytes([3])),))
    check(st[0] == 200 and st[2] == ("same", 1, None), "8: lobby A's reservation keeps c = 1 (%s)" % (st,))
    mc.stop()
    hc.stop()

    # 7. the journals
    mr = index_records(os.path.join(work, "member"))
    got = [(struct.unpack(">I", r[6])[0], r[10], r[2], r[12], struct.unpack(">I", r[14])[0], r[8], r[18], r.get(20))
           for r in mr]
    want = [(1, A, X1, R1, 1, b"\x02", b"\x01", b"\x03"), (2, B, X2, R2, 3, b"\x02", b"\x01", b"\x02"),
            (4, D, X3, R3, 7, b"\x02", b"\x01", b"\x00"), (8, F, X5, R5, 9, b"\x02", b"\x01", b"\x01")]
    check(got == want, "7: the member's journal holds exactly the channel_index records of c = 1, 2, 4 and 8, each "
          "with its lobby, channel, round, key index, role 2, state 1 and depth (%s)" % (got,))
    check(all(struct.unpack(">I", r[4])[0] == 0 and 16 not in r for r in mr), "7: epoch 0; no position on a member")
    hr = index_records(os.path.join(work, "host"))
    got = [(struct.unpack(">I", r[6])[0], r[10], r[8], r[16], r[18], 20 in r) for r in hr]
    check(got == [(1, A, b"\x01", b"\x00\x01", b"\x01", False), (8, F, b"\x01", b"\x00\x02", b"\x01", False)],
          "7: the host's journal holds c = 1 and 8, role 1, the member's position, no depth (%s)" % (got,))


if __name__ == "__main__":
    sys.exit(main())
