#!/usr/bin/env python3
"""program_composite (docs/notes/composite-node.md, P4.1): a host and a
member, each with two test engines (areas 0x7e57 and 0x7e58), through their
real runners and the journal stand-in, test commands on standard input.

    python3 -I composite.py PATH_TO_GAZPACHO_TEST WORK_DIR

  1. Both engines ping and get replies; each engine's records carry its own
     area; each engine's timer (both id 1) fires only into its own engine.
  2. A hand-off: engine A saves, sets a timer and hands off to engine B, which
     saves: one batch holds both records (--test-dump-journal). Killed after
     the save and before its confirmation, the restarted host holds both or
     neither. A variant where A sends between its saves trips the test-build
     check: a node error, a restart from storage, nothing of it saved.
  3. A node error in engine B: the node restarts from storage; nothing of the
     failed step is in the journal (the GZ_ERR_FAILED after it: a unit test).
  4. A scope-valid lobby kind for a scope with no slot, from the member's
     host: dropped and counted on the member. On the host, a member's hello
     for an unknown scope gets lobby state 0, and 30 such hellos in a second
     get one answer.
  5. Slot generations: a slot whose engine sets a timer is closed and another
     opened: the first timer never fires into the second.
  6. Both engines watch one txid at depths 1 and 3: one watch, raised to 3;
     a report reaches both.
  7. A storage failure in the middle: one in-process restart; the engines'
     timers fire only after the new start (none was set again).
Review fixes (PR 41):
  4. The host closes the member's connection with the transport's warning at
     the twentieth ignored hello: exactly twenty are counted, nothing after
     the close reaches the node (an adapter that ignores DISCONNECT, or one
     that goes on delivering what it had read, fails here).
  8. CONNECT: a bad address is refused to the person (400 bad_address),
     nothing saved, never fatal; an address the resolver refuses is a counted
     failure retried with backoff, live and across restarts; a bad target
     already in storage is passed over at every start.
  9. Seventy watches: sixteen taken, the rest refused (409), no node error.
 10. Thirty-three seats on one slot: the 33rd refused (409), no node error.
 11. A 200,000-byte message (split by the transport) and a DISCONNECT after
     it in one list: the member receives it whole; the close never drops it.
 12. SET_SEATED reaches the transport: with room for two connections, a
     seated member is never evicted for a newcomer; an unseated one is.
Channels (SL2-E1a, SL2-E1b), over the stand-in leaf of the test command:
 13. Both sides open a channel; the messages cross the transport: both hold
     commitment 0 with the same txid, and the member watches the funding
     outpoint. The host's update_fee 150: the member signs the host's
     commitment 1 and holds the revocation of commitment 0, whose txid is the
     one the host completed. No member balance is credited, on either side.
 14. The member's watch: the funding output spent by the host's latest
     commitment or by a stranger triggers no penalty; spent by the revoked
     commitment 0, the member broadcasts the penalty, which spends that
     commitment's to_local and pays only the member's payout script, its fee
     the penalty rate's. A member restarted from storage does it again. A
     member that did not watch the funding output (a missed watch) triggers
     nothing, and this case fails.
 15. The locked watcher (SL2-D1), from the penalty file alone: the unlocked
     member appends its S3 entry and only then raises the store record's
     count. Restarted locked with its key store, it watches the channel
     output and, past the end date, answers the revoked commitment 0 with
     the same penalty (it pays only the member's payout script), not the
     host's latest; its log holds the claim. Without a key store nobody
     watches: the revoked commitment gets no penalty (the loss). A file cut
     short is used for what it holds and said (penalty_file_short). At the
     next unlock the file is rebuilt from the journal, and the claim is
     "reported while locked, not yet checked" until the chain shows its
     penalty spending what the file's penalty spends.
 16. Design 2 (W3): with a design-2 factory's bundle in its folder (written
     by tests/regtest/exit_regtest under its key store), the locked member
     loads it and runs W1's payout procedure: nothing one block before E;
     at E the distribution, with its anchor-only child, spending the funding
     output and paying 201,143 + 3 x 201,142 (member 2: 201,142), anchor
     240, fee 26; never a tree transaction; its step saved as the watcher's
     own. (Run when the third argument names exit_regtest.)
 17. Many factories (quick read of #207, H1 and M1): the member's journal
     holds the exit records of 17 design-2 factories, as the engine saved
     them: 16 whose exits ended (paid by the distribution) and one live with
     its payouts held. The unlocked start runs (no fatal; the penalty file
     ok), the program writes the bundle itself with the live factory alone,
     and the revoked commitment still gets its penalty. Then locked, the
     program pays the live factory at E from the bundle it wrote, as in 16.
     17c: of two attempts of one lobby, the one whose channel index is
     retired leaves the bundle, and no other.
Payments (SL2-E2b):
 18. The member shows its channel (view kind 13). Its invoice, its can_pay
     and its payment are refused, not_live: no channel the program makes
     passes L1. The host has no member channel (no_channel); malformed
     arguments are refused 400.
 19. Row 234: the member stopped right once the batch holding chan_spend is
     durable has broadcast no penalty and shown no channel view since the
     spend; restarted, it shows the channel again and broadcasts the same
     penalty. With rule 28 off (--rule-off 28, gazpacho-test-off28) the
     penalty and the view come first.
Every process asserts that no node-error line appears, except where the case
is about one.
"""
import hashlib
import http.client
import json
import os
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import (Checks, Proc, area, cmd, journal_types, kill_all, parse_journal, peer_id, run,  # noqa: E402
                         tlv)

check = Checks()
A, B = 0x7e57, 0x7e58
TE_CONNECT, TE_TIMER, TE_HANDOFF, TE_FAIL, TE_WATCH, TE_SEND = 0x7e01, 0x7e02, 0x7e03, 0x7e04, 0x7e05, 0x7e06
SLOT_OPEN, SLOT_CLOSE, SLOT_SEAT = 0x7e80, 0x7e81, 0x7e82
CH_KEYS, CH_OPEN, CH_FEE, CH_STATUS, CH_ADD, CH_GATE = 0x7e90, 0x7e91, 0x7e92, 0x7e93, 0x7e94, 0x7e95
SET_CONDITIONS = 0x0d03
FEE_CAP = 1000            # sat/kvB: the member's max_tree_feerate (terms.md 9), the default update_fee ceiling (C463)
CH_PENALTY_RATE = 10000   # sat/kvB, the channel part's penalty_rate (core/node/chanpart.c)
PAY_INVOICE, PAY_SEND, PAY_CHECK = 0x0601, 0x0602, 0x0603   # the payment calls (gazpacho/view.h, SL2-E2b)
REC_CHAN_SPEND = 0x00050016   # chan_spend (row 234)
TE_WATCH_LIMIT = 16
IL_DROP, IL_REFUSE_DEADLINE = 2, 5      # gazpacho/idle_lock.h: GZ_IL_DROP, GZ_IL_REFUSE_DEADLINE
IL_K_FEE_SHORT, IL_K_CHAIN_IN_DOUBT = 3, 4   # gz_il_kind_t
BURIAL = 3   # the locked watcher's burial depth: B's default (program/lwatch.c LW_BURIAL)


def K_wait(cond, timeout=10.0):
    """cond() true within timeout seconds."""
    end = time.time() + timeout
    while time.time() < end:
        if cond():
            return True
        time.sleep(0.05)
    return cond()

def results_since(p, mark):
    """(status, error) of every command-result line from `mark` on."""
    out = []
    for line in p.lines[mark:]:
        if line.startswith("command-result ") or " command-result " in line:
            st = line.split("status=")[1].split()[0]
            er = line.split("error=")[1].split()[0] if "error=" in line else "-"
            out.append((int(st), er))
    return out


def wait_results(p, mark, n, timeout=20):
    end = time.time() + timeout
    while time.time() < end and len(results_since(p, mark)) < n:
        time.sleep(0.05)
    return results_since(p, mark)


def append_batch(path, records):
    """Append one batch of `records` [(type, bytes)] to a stopped program's
    journal stand-in, under its newest incarnation and the next sequence, as
    an earlier program would have saved it (gzp_harness.parse_journal's
    format)."""
    folder = os.path.dirname(path)
    if not os.path.exists(path) and os.path.exists(os.path.join(folder, "journal.gzj")):
        # The sealed journal: saved through the program (--test-append-batch).
        from gzp_harness import LAST_TEST_EXE, unlock_args
        with open(os.path.join(folder, "identity")) as fh:
            role, network = fh.read().split()
        hexs = "".join(struct.pack(">II", t, len(b)).hex() + b.hex() for t, b in records)
        net = ["--test-regtest"] if network == "regtest" else ["--network", network]   # as gzp_harness.dump_journal
        r = subprocess.run(unlock_args([LAST_TEST_EXE, "--data-dir", folder, "--role", role] + net +
                                       ["--no-chain", "--no-interface", "--test-append-batch", hexs]),
                           capture_output=True, text=True, timeout=120)
        assert r.returncode == 0, r.stdout + r.stderr
        return
    with open(path, "rb") as fh:
        data = fh.read()
    inc, seq, off = 0, 0, 16
    while off + 8 <= len(data):
        tag, ln = struct.unpack(">II", data[off:off + 8])
        body = data[off + 8:off + 8 + ln]
        if tag == 0x494e434e:
            inc, seq = struct.unpack(">Q", body)[0], 0
        elif tag == 0x42544348:
            seq = max(seq, struct.unpack(">Q", body[8:16])[0])
        off += 8 + ln + 32
    body = struct.pack(">QQI", inc, seq + 1, len(records))
    for t, b in records:
        body += struct.pack(">II", t, len(b)) + b
    head = struct.pack(">II", 0x42544348, len(body))
    with open(path, "ab") as fh:
        fh.write(head + body + hashlib.sha256(head + body).digest())


def host(exe, work, logs, name, *extra):
    return Proc(name, [exe, "--data-dir", os.path.join(work, "host"), "--role", "host", "--listen", "127.0.0.1:0",
                       "--name", "host", "--no-chain", "--no-interface", "--test-engines", "2",
                       "--test-commands"] + list(extra), logs, stdin=True)


def member(exe, work, logs, name, hkey, port, *extra):
    return Proc(name, [exe, "--data-dir", os.path.join(work, "member"), "--role", "member", "--name", "member",
                       "--no-chain", "--no-interface", "--test-engines", "2", "--test-commands",
                       "--reconnect-ms", "100", "--connect", "%s@127.0.0.1:%s" % (hkey, port)] + list(extra),
                logs, stdin=True)


def dump(exe, work, who):
    code, out = run(exe, "--data-dir", os.path.join(work, who), "--role", who, "--no-chain", "--no-interface",
                    "--test-dump-journal")
    batches, cur = [], None
    for line in out.splitlines():
        if line.startswith("journal-batch"):
            cur = []
            batches.append(cur)
        elif line.startswith("journal-record") and cur is not None:
            cur.append(int(line.split("type=")[1].split()[0], 16))
    return code, batches


def no_node_error(p, what):
    check(p.count(r"node-error") == 0, "%s: no node-error line" % what)


def fields(line):
    """The key=value words of a log line."""
    return dict(w.split("=", 1) for w in line.split() if "=" in w)


def internal(display):
    """A txid as the chain hashes it, from the display order the logs use."""
    return bytes.fromhex(display)[::-1].hex()


def varint(b, i):
    v = b[i]
    if v < 0xfd:
        return v, i + 1
    n = {0xfd: 2, 0xfe: 4, 0xff: 8}[v]
    return int.from_bytes(b[i + 1:i + 1 + n], "little"), i + 1 + n


def parse_tx(raw):
    """(txid display, inputs [(prev display, vout)], outputs [(value, script)], vsize) of a raw transaction."""
    i, seg = 4, raw[4] == 0 and raw[5] == 1
    if seg:
        i = 6
    start_in = i
    n_in, i = varint(raw, i)
    ins = []
    for _ in range(n_in):
        prev, vout = raw[i:i + 32][::-1].hex(), struct.unpack("<I", raw[i + 32:i + 36])[0]
        ln, i = varint(raw, i + 36)
        i += ln + 4
        ins.append((prev, vout))
    n_out, i = varint(raw, i)
    outs = []
    for _ in range(n_out):
        val = struct.unpack("<Q", raw[i:i + 8])[0]
        ln, i = varint(raw, i + 8)
        outs.append((val, raw[i:i + ln]))
        i += ln
    end_out = i
    if seg:
        for _ in range(n_in):
            items, i = varint(raw, i)
            for _ in range(items):
                ln, i = varint(raw, i)
                i += ln
    stripped = raw[:4] + raw[start_in:end_out] + raw[i:i + 4]
    weight = 3 * len(stripped) + len(raw)
    txid = hashlib.sha256(hashlib.sha256(stripped).digest()).digest()[::-1].hex()
    return txid, ins, outs, (weight + 3) // 4


LOGS = [None]
CONNECT = [None]
PROCS = [None]


def channel_cases(exe, work, logs, procs, rule_off=0):
    """Cases 13 to 19: a channel between a host and a member programs; the
    locked watcher (15); design 2 and many factories (16, 17: with
    exit_regtest); its payment calls (18); row 234 (19). `rule_off` 28:
    the program built with rule 28 off (core/channel's channel_rules.h),
    whose case 19 shows what it stops."""
    LOGS[0] = logs
    PROCS[0] = procs
    hc = Proc("host-ch", [exe, "--data-dir", os.path.join(work, "host-ch"), "--role", "host", "--listen",
                          "127.0.0.1:0", "--name", "hostch", "--no-chain", "--no-interface", "--test-commands"],
              logs, stdin=True)
    procs.append(hc)
    hkey = hc.wait_for(r"host key=([0-9a-f]{66})").group(1)
    port = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)").group(1)
    CONNECT[0] = "%s@127.0.0.1:%s" % (hkey, port)

    # SL2-D1: the member's key store stand-in (KB and the store record),
    # outside its data folder, as the OS key store is
    key_store = os.path.join(work, "member-ch-keystore")
    os.makedirs(key_store, exist_ok=True)

    def start_member(name, *extra, locked=False, store=True):
        args = [exe, "--data-dir", os.path.join(work, "member-ch"), "--role", "member", "--name", "memberch",
                "--no-chain", "--no-interface", "--test-commands", "--reconnect-ms", "100",
                "--connect", "%s@127.0.0.1:%s" % (hkey, port)] + list(extra)
        if store:
            args += ["--test-key-store", key_store]
        if locked:
            args += ["--test-stay-locked"]
        p = Proc(name, args, logs, stdin=True)
        procs.append(p)
        if not locked:
            check(p.wait_for(r"connected peer=%s" % peer_id(hkey), timeout=20) is not None, "13: %s connects" % name)
        return p

    mc = start_member("member-ch")
    mkey = mc.wait_for(r"member key=([0-9a-f]{66})").group(1)
    scope, index, c = bytes([0x21]) * 32, struct.pack(">I", 3), struct.pack(">I", 7)

    def keys(p, role):
        mark = p.mark()
        p.send(cmd(CH_KEYS, (12, scope), (14, index), (16, c)))
        m = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark)
        return fields(m.group(1)) if m else None

    hk, mk = keys(hc, "host"), keys(mc, "member")
    if not (hk and mk):
        check(False, "13: both sides give their channel keys")
        return
    check(mk["pay"] == "00" * 33 and mk["payout"].startswith("5120") and hk["K"] == "00" * 33,
          "13: the member has no payment basepoint and a BIP 86 payout script; the host no K")

    def bp(k):
        return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

    def member_open():
        mc.send(cmd(CH_OPEN, (12, bytes.fromhex(hkey)), (14, scope), (16, index), (18, c),
                    (20, bytes.fromhex(hk["factory"])), (22, bp(hk))))

    # Decision C463: the member's update_fee ceiling is its own condition, by default its
    # max_tree_feerate. With no conditions saved it has none, and the channel is refused:
    # nothing opened, nothing watched.
    mmark = mc.mark()
    member_open()
    check(mc.wait_for(r"command-result .*status=409 error=no_fee_cap", start=mmark, timeout=10) is not None,
          "13: a member without a fee cap in its conditions is refused the channel (409 no_fee_cap)")
    time.sleep(0.5)
    check(mc.find(r"chan-opened|watch-outpoint", start=mmark)[0] is None,
          "13: the refused channel is neither opened nor watched")
    mmark = mc.mark()
    mc.send(cmd(SET_CONDITIONS, (12, struct.pack(">BHQIIIHBB", 0, 0, 0, FEE_CAP, 0, 0, 0, 0, 0)),
                (14, struct.pack(">I", 0))))
    check(mc.wait_for(r"command-result .*status=200", start=mmark, timeout=10) is not None,
          "13: the member saves conditions with a fee cap of %d sat/kvB" % FEE_CAP)

    mmark, hmark = mc.mark(), hc.mark()
    member_open()
    mo = mc.wait_for(r"node-log chan-opened channel=(\w+) role=member funding=(\w+):0 amount=(\d+)", start=mmark)
    hc.send(cmd(CH_OPEN, (12, bytes.fromhex(mkey)), (14, scope), (16, index), (18, c),
                (20, bytes.fromhex(mk["factory"])), (22, bp(mk)), (24, bytes.fromhex(mk["K"])),
                (26, bytes.fromhex(mk["payout"]))))
    ho = hc.wait_for(r"node-log chan-opened channel=(\w+) role=host funding=(\w+):0 amount=(\d+)", start=hmark)
    if not (mo and ho):
        check(False, "13: both sides open the channel")
        return
    chan, funding, amount = mo.group(1), mo.group(2), int(mo.group(3))
    check(ho.group(2) == funding and int(ho.group(3)) == amount == 1000500,
          "13: both sides' signers derive the same funding outpoint and amount (%s)" % amount)
    check(mc.wait_for(r"watch-outpoint txid=%s vout=0" % internal(funding), start=mmark, timeout=5) is not None,
          "14: the member watches the funding outpoint")
    h0 = hc.wait_for(r"node-log chan-own channel=%s n=0 txid=(\w+)" % chan, start=hmark, timeout=20)
    m0 = mc.wait_for(r"node-log chan-own channel=%s n=0 txid=(\w+)" % chan, start=mmark, timeout=20)
    s0 = mc.wait_for(r"node-log chan-signed-other channel=%s n=0 txid=(\w+)" % chan, start=mmark, timeout=20)
    check(h0 is not None and m0 is not None and s0 is not None and s0.group(1) == h0.group(1),
          "13: commitment 0 completes on both sides over the transport; the member signed the host's own")
    if not (h0 and s0):
        return
    revoked = h0.group(1)
    if not rule_off:
        payment_cases(mc, hc, chan, mmark)

    def status(p):
        mark = p.mark()
        p.send(cmd(CH_STATUS, (12, bytes.fromhex(chan))))
        m = p.wait_for(r"node-log (chan-status .*)", start=mark)
        # its own command-result too, so a later command's result is not confused with this one's
        p.wait_for(r"command-result .*status=200", start=mark, timeout=10)
        return fields(m.group(1)) if m else {}

    # 13. update_fee: the host's commitment 1, the revocation of 0 -------------
    mmark, hmark = mc.mark(), hc.mark()
    hc.send(cmd(CH_FEE, (12, bytes.fromhex(chan)), (14, struct.pack(">I", 150))))
    rv = mc.wait_for(r"node-log chan-revoked channel=%s n=0 txid=(\w+) penalties=(\d+)" % chan, start=mmark, timeout=20)
    h1 = hc.wait_for(r"node-log chan-own channel=%s n=1 txid=(\w+)" % chan, start=hmark, timeout=20)
    check(rv is not None and rv.group(1) == revoked and rv.group(2) == "4",
          "13: the member holds the revocation of the host's commitment 0, the zero-balance to_local's ladder of "
          "four rungs (10.3a)")
    check(h1 is not None and h1.group(1) != revoked, "13: the host completes its commitment 1")
    ms, hs = status(mc), status(hc)
    check(ms.get("other_n") == "1" and ms.get("other_revoked") == "0" and ms.get("entries") == "1" and
          ms.get("penalties") == "4" and ms.get("revoked_high") == "0" and ms.get("failed") == "0",
          "13: the member's channel: other_n 1, 0 revoked, one entry and its four rungs (%s)" % ms)
    check(ms.get("member_balance") == "0" and hs.get("member_balance") == "0",
          "13: no member balance is credited (member %s, host %s)" % (ms.get("member_balance"), hs.get("member_balance")))
    # C513: the channel part asks the node's zero-balance gate at the open and at every credit. A stand-in
    # channel's leaf is in no held round, so the gate answers UNKNOWN: closed at the open and for one more sat.
    check(ms.get("gate") == "0" and ms.get("credit_gate") == "0" and hs.get("gate") == "0" and
          hs.get("credit_gate") == "0",
          "13: the zero-balance gate is closed for a channel of no held design-2 factory, at the open and for a "
          "credit (member %s/%s, host %s/%s)" % (ms.get("gate"), ms.get("credit_gate"), hs.get("gate"),
                                                  hs.get("credit_gate")))
    check(hs.get("own_n") == "1" and h1 is not None and hs.get("own_txid") == h1.group(1),
          "13: the host's latest own commitment is 1")
    if not (rv and h1):
        return
    latest = h1.group(1)

    # 13. revgate M-1: a credit tried at node level. The host's own offer is refused by its gate and sends
    # nothing. Then a hostile host (the test command skips the host's gate for one offer) sends update_add_htlc
    # and its commitment: the member fails the channel, credits nothing, signs nothing and saves no record of
    # the payment, before and after a restart (the journal checks follow the restart below).
    pay_hash = hashlib.sha256(b"revgate M-1: a hostile host's add").digest()
    add_args = [(12, bytes.fromhex(chan)), (14, struct.pack(">Q", 5000)), (16, pay_hash), (18, struct.pack(">I", 1000))]
    # A tip first: without one the member's commit-time checks (L8 needs the chain) refuse every payment, so a
    # broken gate would be hidden behind them; with it, a credit the gate let through would be signed and saved.
    for p in (mc, hc):
        p.send("tip 150")
    time.sleep(0.5)

    def add(extra):
        for _ in range(40):   # the host's engine may still be finishing commitment 1's exchange
            hmark = hc.mark()
            hc.send(cmd(CH_ADD, *(add_args + extra)))
            r = hc.wait_for(r"command-result .*status=(\d+)(?: error=(\w+))?", start=hmark, timeout=10)
            if r is None or r.group(2) != "not_ready":
                return r
            time.sleep(0.25)
        return r

    m_before, h_before = status(mc), status(hc)
    mmark = mc.mark()
    r = add([])
    time.sleep(0.5)
    m_after, h_after = status(mc), status(hc)
    check(r is not None and r.group(1) == "409" and r.group(2) == "refused",
          "13: the host's own offer to the member is refused by its zero-balance gate (%s)" %
          (r.group(0) if r else None))
    check(mc.count(r"chan-failed", start=mmark) == 0 and m_after.get("failed") == "0" and
          all(m_after.get(f) == m_before.get(f) for f in ("own_n", "own_txid", "other_n", "other_txid")) and
          all(h_after.get(f) == h_before.get(f) for f in ("own_n", "own_txid", "other_n", "other_txid")),
          "13: ... and nothing is sent: both sides' commitments are as before (member %s, host %s)" % (m_after, h_after))
    mmark = mc.mark()
    r = add([(20, b"\x01")])
    check(r is not None and r.group(1) == "200", "13: the hostile host's offer goes out, past its own gate (%s)" %
          (r.group(0) if r else None))
    failed = mc.wait_for(r"node-log chan-failed channel=%s" % chan, start=mmark, timeout=10)
    time.sleep(0.5)
    m_hostile = status(mc)
    check(failed is not None and m_hostile.get("failed") == "1",
          "13: the member fails the channel on the host's update_add_htlc (CN-17) (%s)" % m_hostile)
    check(m_hostile.get("member_balance") == "0" and m_hostile.get("credit_gate") == "0",
          "13: ... credits the member nothing (%s)" % m_hostile.get("member_balance"))
    check(all(m_hostile.get(f) == m_before.get(f) for f in ("own_n", "own_txid", "other_n", "other_txid")) and
          mc.count(r"chan-own|chan-signed-other|chan-revoked", start=mmark) == 0,
          "13: ... and signs nothing: its own commitment %s/%s and the host's %s/%s are as before" %
          (m_hostile.get("own_n"), m_hostile.get("own_txid"), m_hostile.get("other_n"), m_hostile.get("other_txid")))

    def spend(p, spender, what):
        mark = p.mark()
        p.send("chain-spend %s 0 %s 1" % (internal(funding), internal(spender)))
        m = p.wait_for(r"node-log chan-spent channel=%s what=(\S+)" % chan, start=mark, timeout=10)
        time.sleep(0.3)
        return mark, (m.group(1) if m else None)

    # 14a. fix round 3 (D-chainwire-17): one chain source's verified spend (GZ_CHAIN_SPEND_ONE_SOURCE) -------------
    # Only a breach is answered (its penalties sent: refused by the network unless the revoked commitment is out);
    # the channel is never marked on chain, no breach is held, nothing is recorded: payments go on.
    def spend_one(p, spender):
        mark = p.mark()
        p.send("chain-spend-one %s 0 %s" % (internal(funding), internal(spender)))
        m = p.wait_for(r"node-log chan-(?:breach|spent)-one-source channel=%s what=(\S+)" % chan, start=mark,
                       timeout=10)
        time.sleep(0.3)
        return mark, (m.group(1) if m else None)

    mark, what = spend_one(mc, "ab" * 32)
    st1 = status(mc)
    check(what == "unknown" and st1.get("on_chain") == "0" and mc.count(r"chan-penalty", start=mark) == 0 and
          mc.count(r"node-log chan-spent ", start=mark) == 0 and mc.count(r"test-broadcast-raw", start=mark) == 0,
          "14a: a made-up spender from one source: logged only, nothing sent, the channel not on chain (%s %s)" %
          (what, st1.get("on_chain")))
    mark, what = spend_one(mc, latest)
    check(what == "close-host" and status(mc).get("on_chain") == "0" and mc.count(r"chan-penalty", start=mark) == 0 and
          mc.count(r"test-broadcast-raw", start=mark) == 0,
          "14a: the host's latest commitment from one source: logged only, the channel not on chain (%s)" % what)
    mark, what = spend_one(mc, revoked)
    pen1 = mc.wait_for(r"node-log chan-penalty-one-source channel=%s txid=(\w+) spends=(\w+):(\d+)" % chan,
                       start=mark, timeout=10)
    raw1 = mc.wait_for(r"test-broadcast-raw len=\d+ hex=([0-9a-f]+)", start=mark, timeout=10)
    check(what == "breach" and pen1 is not None and raw1 is not None and pen1.group(2) == revoked and
          parse_tx(bytes.fromhex(raw1.group(1)))[0] == pen1.group(1),
          "14a: a revoked commitment from one source: its penalty broadcast at once (%s)" % what)
    check(status(mc).get("on_chain") == "0" and mc.count(r"node-log chan-spent ", start=mark) == 0 and
          mc.count(r"node-log chan-penalty channel=", start=mark) == 0,
          "14a: ... and nothing else: not on chain, no breach held, no spend recorded")
    # fix round 4 (rev415g/h finding 2): the watch tells a verified spender again while it is still reported and
    # not agreed (every ten minutes); each telling sends the penalty again, and still nothing is held
    n_first = mc.count(r"node-log chan-penalty-one-source channel=%s" % chan, start=mark)
    mark, what = spend_one(mc, revoked)
    raw1b = mc.wait_for(r"test-broadcast-raw len=\d+ hex=([0-9a-f]+)", start=mark, timeout=10)
    check(what == "breach" and raw1b is not None and raw1b.group(1) == raw1.group(1) and n_first >= 1 and
          mc.count(r"node-log chan-penalty-one-source channel=%s" % chan, start=mark) == n_first and
          status(mc).get("on_chain") == "0" and mc.count(r"node-log chan-penalty channel=", start=mark) == 0,
          "14a: told again: the same penalty broadcast again, still nothing held")
    # (no breach held: the agreed breach below is answered in full, as before)

    # 14. the member's watch ----------------------------------------------------
    mark, what = spend(mc, latest, "close-host")
    check(what == "close-host" and mc.count(r"chan-penalty", start=mark) == 0 and
          mc.count(r"test-broadcast-raw", start=mark) == 0,
          "14: the funding output spent by the host's latest commitment: no penalty (%s)" % what)
    mark, what = spend(mc, "ab" * 32, "unknown")
    check(what == "unknown" and mc.count(r"chan-penalty", start=mark) == 0,
          "14: spent by a stranger: reported, no penalty (%s)" % what)

    def breach(p, run_name, cap=10000, entry=True):
        mark, what = spend(p, revoked, "breach")
        pen = p.wait_for(r"node-log chan-penalty channel=%s target=0 txid=(\w+) spends=(\w+):(\d+) in=(\d+) "
                         r"out=(\d+) fee=(\d+)" % chan, start=mark, timeout=10)
        raw = p.wait_for(r"test-broadcast-raw len=\d+ hex=([0-9a-f]+)", start=mark, timeout=10)
        check(what == "breach" and pen is not None and raw is not None,
              "14: %s: the revoked commitment 0 on chain triggers the penalty and its broadcast" % run_name)
        if not (pen and raw):
            return None
        txid, ins, outs, vsize = parse_tx(bytes.fromhex(raw.group(1)))
        vin, vout_v, fee = int(pen.group(4)), int(pen.group(5)), int(pen.group(6))
        check(txid == pen.group(1) and ins == [(revoked, int(pen.group(3)))] and pen.group(2) == revoked,
              "14: %s: the broadcast is the penalty, spending the revoked commitment's output" % run_name)
        check(outs == [(vout_v, bytes.fromhex(mk["payout"]))],
              "14: %s: it pays only the member's payout script, %d sat" % (run_name, vout_v))
        check(vin == vout_v + fee and fee == -(-CH_PENALTY_RATE * vsize // 1000) and vout_v > 0,
              "14: %s: in %d = out %d + fee %d, the fee the penalty rate's for %d vB" % (run_name, vin, vout_v, fee, vsize))
        # B0-10 (rows 234, 239): judged by the absolute fee cap. Over it the penalty still goes, its fee far
        # below the revoked output it takes back (FC-2); and its activity entry, once per penalty.
        judged = p.wait_for(r"node-log chan-penalty channel=%s target=0 txid=%s .* fee=%d cap=(\d+) verdict=(\d)"
                            % (chan, txid, fee), start=mark, timeout=10)
        check(judged is not None and int(judged.group(1)) == cap and
              int(judged.group(2)) == (0 if fee <= cap else 1) and fee < vin,
              "B0-10: %s: the penalty judged by the cap %d: fee %d, verdict %s (sent)" %
              (run_name, cap, fee, judged.group(2) if judged else None))
        time.sleep(0.3)
        acts = p.count(r"activity saved .* kind=old_state_answered ", start=mark)
        if entry:
            act = p.wait_for(r"activity saved seq=\d+ id=act_\d+ kind=old_state_answered who=the_app rule=breach_penalty "
                             r"lobby=- copy=1 txid=%s amount=%d fee=%d replaces=- cap=%d verdict=within_cap"
                             % (txid, vout_v, fee, cap), start=mark, timeout=10)
            check(act is not None and acts == 1,
                  "B0-10: %s: one activity entry for the penalty: its txid, %d sat to the member, fee %d, cap %d (%d)"
                  % (run_name, vout_v, fee, cap, acts))
        else:
            check(acts == 0, "B0-10: %s: the same penalty again writes no second entry (%d)" % (run_name, acts))
        return txid, int(pen.group(3))

    il_params = [None]   # the last probe's refusal params, as the lock call would send them

    def il_probe(p):
        # the idle lock's holds as the node gives them, and the manual lock's answer over them (test-il-*)
        mark = p.mark()
        p.send("il-holds")
        hl = p.wait_for(r"test-il-holds items=(\d+) ", start=mark, timeout=10)
        mn = p.wait_for(r"test-il-manual answer=(-?\d+) frozen=(\d+)", start=mark, timeout=5)
        pj = p.wait_for(r"test-il-params (\{.*\})$", start=mark, timeout=5)
        try:
            il_params[0] = json.loads(pj.group(1)) if pj else None
        except ValueError:
            il_params[0] = None
        items = [tuple(int(x) for x in m.groups()) for m in
                 (re.search(r"test-il-item i=\d+ kind=(\d+) amount=(\d+) by=(\d+)", l) for l in p.lines[mark:]) if m]
        return (int(hl.group(1)) if hl else None), items, (mn.groups() if mn else None)

    first = breach(mc, "running")
    check(mc.count(r"pfile-append n=0 count=1 record_count=1") == 1,
          "15: the member's S3 entry went to its penalty file, the store record's count raised after it")
    # revlbb N1 (RULE-IL:NODE_H3C): a breach whose penalty is not buried holds the lock, an undated
    # fee_short of the channel's amount, then chain_in_doubt; the manual lock is refused, the freeze lifted.
    n_il, il_items, il_man = il_probe(mc)
    check(n_il == 2 and il_items == [(IL_K_FEE_SHORT, amount, 0), (IL_K_CHAIN_IN_DOUBT, 0, 0)],
          "N1: an unburied penalty holds the lock, fee_short of %d sat, undated, then chain_in_doubt (%s %s)"
          % (amount, n_il, il_items))
    check(il_man == (str(IL_REFUSE_DEADLINE), "0"), "N1: the manual lock is refused, the freeze lifted (%s)" % (il_man,))
    ip = il_params[0] or {}
    check(ip.get("amount_sat") == amount and "deadline_height" in ip and ip["deadline_height"] is None and
          [i.get("kind") for i in ip.get("items", [])] == ["fee_short", "chain_in_doubt"] and
          ip["items"][0].get("deadline", 0) is None,
          "revlbb L-a: every item undated, the refusal sends deadline_height null, not 0 (%s)" % ip)
    first, t0_vout = first if first else (None, None)
    # rev2nd200 H-1: exit.md 5.4, "the sender rebroadcasts every block" until
    # the penalty is buried. After the breach's one broadcast, three new tips
    # must each send the penalty again (a refused or lost first broadcast must
    # not leave the revoked to_local to the host after W).
    mark = mc.mark()
    for h in (201, 202, 203):
        mc.send("tip %d" % h)
        time.sleep(0.3)
    status(mc)   # commands run in order: every tip's broadcasts are logged before the status's result
    n_again = mc.count(r"test-broadcast-raw", start=mark)
    check(n_again >= 3, "rev2nd200 H-1: the penalty is rebroadcast at every new tip (%d broadcasts over 3 tips)"
          % n_again)

    def tips(p, heights):
        mark = p.mark()
        for h in heights:
            p.send("tip %d" % h)
            time.sleep(0.3)
        status(p)   # commands run in order: every tip's broadcasts are logged before the status's result
        return p.count(r"test-broadcast-raw", start=mark)

    def input_spent(p, spender, conf):
        mark = p.mark()
        p.send("chain-spend %s %d %s %d" % (internal(revoked), t0_vout, internal(spender), conf))
        time.sleep(0.4)
        return mark

    if first:
        # The penalty confirmed: no longer sent; a reorganisation back to 0: sent again (rev2nd200 H-1).
        input_spent(mc, first, 1)
        n1 = tips(mc, (204, 205))
        check(n1 == 0, "fix round: a penalty whose input it spends with a confirmation is not sent again (%d)" % n1)
        input_spent(mc, first, 0)
        n2 = tips(mc, (206, 207))
        check(n2 == 2 * 4, "fix round: taken back by a reorganisation, its four rungs are sent at every tip again (%d)" % n2)
        # A second spender of the funding output (channel.md 10.3b; reviews rev421c M-1, rev421d finding 1). The
        # host's latest commitment named unconfirmed, then five deep: the breach is NOT over: nothing is dropped,
        # the penalty input stays watched and its four rungs go out at every tip.
        unw = r"unwatch txid=%s vout=%d tx=0" % (internal(revoked), t0_vout)
        for conf, h in ((0, 208), (5, 209)):
            mark = mc.mark()
            mc.send("chain-spend %s 0 %s %d" % (internal(funding), internal(latest), conf))
            kept = mc.wait_for(r"node-log chan-breach-kept channel=%s .* conf=%d" % (chan, conf), start=mark, timeout=10)
            n3 = tips(mc, (h,))
            check(kept is not None and mc.count(r"node-log chan-breach-dropped", start=mark) == 0 and
                  mc.count(unw, start=mark) == 0 and n3 == 4,
                  "10.3b: another funding spender at %d confirmations drops nothing: the breach's four rungs go out "
                  "at the next tip, its input still watched (%d)" % (conf, n3))
        # Six deep (CHP_BURY) the chain has chosen it: the breach is over, its input watch freed, nothing sent.
        mark = mc.mark()
        mc.send("chain-spend %s 0 %s 6" % (internal(funding), internal(latest)))
        check(mc.wait_for(r"node-log chan-breach-dropped channel=%s" % chan, start=mark, timeout=10) is not None and
              mc.wait_for(unw, start=mark, timeout=10) is not None,
              "10.3b: another funding spender six deep is final: the breach is dropped and the penalty input's watch freed")
        n3 = tips(mc, (2090, 2091))
        check(n3 == 0, "10.3b: ... and nothing of it is sent at the tips (%d)" % n3)
        # The revoked commitment back (a reorganisation): answered again, then buried.
        again1 = breach(mc, "after the replacement", entry=False)
        check(again1 is not None and again1[0] == first, "fix round: the same penalty when the breach comes back")
        n4 = tips(mc, (210,))
        check(n4 == 4, "fix round: and its four rungs sent at the next tip (%d)" % n4)
        mark = input_spent(mc, first, 6)
        check(mc.wait_for(r"node-log chan-penalty-done channel=%s target=0 by=penalty" % chan, start=mark, timeout=10)
              is not None and
              mc.wait_for(r"unwatch txid=%s vout=%d tx=0" % (internal(revoked), t0_vout), start=mark, timeout=10)
              is not None,
              "fix round: buried 6 deep by the penalty: done, its input watch freed")
        n5 = tips(mc, (211, 212))
        check(n5 == 0, "fix round: a buried penalty is not sent again (%d)" % n5)
        n_il, il_items, il_man = il_probe(mc)
        check(n_il == 0 and il_items == [] and il_man is not None and il_man[0] == str(IL_DROP),
              "N1: the penalty buried, the breach holds nothing, the manual lock would drop (%s %s %s)" % (n_il, il_items, il_man))
    no_node_error(mc, "member after the channel cases")
    no_node_error(hc, "host after the channel cases")
    mc.stop()
    # B0-10: restarted with the fee cap far below the penalty's fee: still sent (FC-2)
    mr = start_member("member-ch-restarted", "--auto-fee-cap-sat", "100")
    check(mr.wait_for(r"node-log chan-resumed channel=%s .*entries=1" % chan, timeout=20) is not None,
          "14: the restarted member reloads its penalty file")
    check(mr.wait_for(r"watch-outpoint txid=%s vout=0" % internal(funding), timeout=10) is not None,
          "14: ... and watches the funding outpoint again")
    again = breach(mr, "restarted", cap=100, entry=False)
    check(first is not None and again is not None and again[0] == first, "14: the same penalty after the restart")
    n6 = tips(mr, (213, 214))
    check(n6 == 2 * 4, "fix round: after a restart the four rungs are sent at every tip again (%d)" % n6)
    rs = status(mr)
    check(rs.get("member_balance") == "0", "13: still no member balance after the restart")
    check(rs.get("gate") == "0" and rs.get("credit_gate") == "0",
          "13: the gate, asked again at the start, is still closed (%s/%s)" % (rs.get("gate"), rs.get("credit_gate")))
    check(rs.get("failed") == "1" and
          all(rs.get(f) == m_before.get(f) for f in ("own_n", "own_txid", "other_n", "other_txid")),
          "13: after the restart the channel the hostile add failed is still failed, its commitments as before (%s)"
          % rs)
    no_node_error(mr, "restarted member")
    mr.stop()

    # 19. row 234: an automatic spend is recorded before it is made, and the
    # channel's view (its balance) shown only after: the member stopped right
    # once the batch with chan_spend is durable has broadcast nothing and
    # shown nothing new yet.
    mx = start_member("member-ch-crash", "--test-crash-after-record", "%08x" % REC_CHAN_SPEND)
    check(mx.wait_for(r"node-log chan-resumed channel=%s " % chan, timeout=20) is not None, "19: the member resumes")
    mark = mx.mark()
    mx.send("chain-spend %s 0 %s 1" % (internal(funding), internal(revoked)))
    crash = mx.wait_for(r"test-crash after-record type=%08x" % REC_CHAN_SPEND, start=mark, timeout=10)
    mx.exit_code()
    at = mx.index_of(r"test-crash after-record", start=mark, timeout=1) if crash else None
    # from the spend's own line: a view of the connection may come just before it
    sp = mx.index_of(r"test-chain-spend vout=0", start=mark, timeout=1)
    before = mx.lines[sp:at] if at is not None and sp is not None else []
    bc = sum(1 for line in before if "test-broadcast-raw" in line)
    vw = sum(1 for line in before if "view kind=13 id=ch_%s " % chan in line)
    if rule_off == 28:
        # rule 28 off: the penalty is broadcast and the channel shown with its
        # balance before the spend is on record; a crash then loses the record
        check(crash is not None and bc == 4 and vw == 1,
              "19: rule 28 off: the penalty broadcast (%d) and the channel shown (%d) before chan_spend is durable"
              % (bc, vw))
    else:
        check(crash is not None and bc == 0 and vw == 0,
              "19: chan_spend is durable before the penalty's broadcast (%d before it) and before the channel's view "
              "(%d before it)" % (bc, vw))
        mr = start_member("member-ch-after-crash")
        check(mr.wait_for(r"node-log chan-resumed channel=%s " % chan, timeout=20) is not None,
              "19: the member resumes after the crash")
        check(mr.wait_for(r"view kind=13 id=ch_%s " % chan, timeout=10) is not None,
              "19: ... and shows the channel again (on chain: no balance)")
        # B0-10: the entry went to storage in the very batch of chan_spend, before the crash: read back at the
        # start, and the penalty sent again writes no second one
        check(first is not None and mr.wait_for(r"activity read seq=\d+ id=act_\d+ kind=old_state_answered .* txid=%s "
                                                % first, timeout=10) is not None,
              "B0-10: the penalty's activity entry was durable with chan_spend, before the crash")
        again = breach(mr, "after the crash", entry=False)
        check(again is not None and again[0] == first, "19: the same penalty after the crash")
        no_node_error(mr, "member after the crash")
        mr.stop()
    if not rule_off:
        # cases 15 to 17 run on the program as built; the rule-off build shows row 234 alone
        locked_cases(exe, work, start_member, chan, funding, revoked, latest, mk, first)
        if EXIT_REGTEST:
            bundle_cases(work, start_member, key_store)
            many_factories_cases(exe, work, logs, start_member, key_store, breach, first)
    hc.stop()

    def records(who):
        return [b for e in parse_journal(os.path.join(work, who, "journal.standin")) if e[0] == "BTCH" for b in e[3]]

    mrec, hrec = records("member-ch"), records("host-ch")
    check(any(pay_hash in b for _, b in hrec),
          "13: the host's journal holds the hostile offer (the search below can see the payment)")
    check(len(mrec) > 0 and not any(pay_hash in b for _, b in mrec),
          "13: no record of the member's holds the payment (no S2 or status with the add, %d records)" % len(mrec))


def payment_cases(mc, hc, chan, mmark):
    """Case 18: the payment calls over a channel (SL2-E2b). Every channel the
    program makes fails L1 (no design-2 factory past the gate), so each call
    is refused, nothing saved; the channel is shown."""
    check(mc.wait_for(r"view kind=13 id=ch_%s version=" % chan, start=mmark, timeout=10) is not None,
          "18: the member shows its channel (view kind 13)")

    def call(p, code, *args):
        mark = p.mark()
        p.send(cmd(code, *args))
        r = wait_results(p, mark, 1)
        why = p.wait_for(r"node-log pay-refused reason=(\w+)", start=mark, timeout=2)
        return (r[0] if r else None), (why.group(1) if why else None)

    u64 = lambda v: struct.pack(">Q", v)  # noqa: E731
    r, why = call(mc, PAY_INVOICE, (12, u64(1000)), (14, u64(3600)))
    check(r == (409, "refused") and why == "not_live",
          "18: L1: no invoice on a channel of no design-2 factory past the gate (%s, %s)" % (r, why))
    inv = bytes(32) + bytes([7]) * 32 + b"\x01" + u64(1000000) + struct.pack(">I", 90) + u64(2 ** 40) + \
        bytes([2]) + bytes(32) + bytes([3]) + bytes(32) + u64(1) + struct.pack(">III", 1000, 1, 58)
    check(len(inv) == 171, "18: the decoded invoice's layout is 171 bytes")
    r, why = call(mc, PAY_CHECK, (12, inv), (14, u64(5000)))
    check(r == (409, "refused") and why == "not_live", "18: L1: can_pay is refused, not_live (%s, %s)" % (r, why))
    r, why = call(mc, PAY_SEND, (12, inv), (14, u64(5000)), (16, u64(1000)), (18, u64(1010)))
    check(r == (409, "refused") and why == "not_live", "18: L1: no payment is sent (%s, %s)" % (r, why))
    r, why = call(hc, PAY_INVOICE, (12, u64(1000)), (14, u64(3600)))
    check(r == (409, "refused") and why == "no_channel",
          "18: the host has no member channel to take a payment on (%s, %s)" % (r, why))
    r, _ = call(mc, PAY_INVOICE, (12, u64(1000)), (14, u64(5)))
    check(r == (400, "bad_value"), "18: an expiry outside 1 h, 1 day, 1 week is refused (%s)" % (r,))
    r, _ = call(mc, PAY_INVOICE, (12, u64(0)), (14, u64(3600)))
    check(r == (400, "bad_amount"), "18: a zero amount is refused (%s)" % (r,))
    r, _ = call(mc, PAY_INVOICE, (12, u64(200001)), (14, u64(3600)))
    check(r == (400, "bad_amount"), "18: an amount above payment_max_sat, 200,001 sat, is refused (rev206b L-2) (%s)"
          % (r,))
    r, why = call(mc, PAY_INVOICE, (12, u64(200000)), (14, u64(3600)))
    check(r == (409, "refused") and why == "not_live", "18: 200,000 sat passes the bound to L1 (%s, %s)" % (r, why))
    r, _ = call(mc, PAY_SEND, (12, inv[:170]), (14, u64(5000)), (16, u64(1000)), (18, u64(1010)))
    check(r == (400, "bad_value"), "18: a short decoded invoice is refused (%s)" % (r,))
    no_node_error(mc, "member after the payment calls")
    no_node_error(hc, "host after the payment calls")


def start_member_dir(exe, work, data_dir, name, locked=False, store="member-ch-behind-keystore"):
    """rev2nd203: a member on its own data folder with the case-15 key store."""
    args = [exe, "--data-dir", data_dir, "--role", "member", "--name", "memberbehind", "--no-chain",
            "--no-interface", "--test-commands", "--reconnect-ms", "100", "--connect", CONNECT[0],
            "--test-key-store", os.path.join(work, store)]
    if locked:
        args += ["--test-stay-locked"]
    p = Proc(name, args, LOGS[0], stdin=True)
    PROCS[0].append(p)
    return p


def locked_cases(exe, work, start_member, chan, funding, revoked, latest, mk, first):
    """Case 15 (SL2-D1): the locked watcher, from the penalty file alone."""
    pfile = os.path.join(work, "member-ch", "watch.gzp")
    check(os.path.exists(pfile) and os.path.getsize(pfile) > 97,
          "15: the unlocked member wrote its penalty file (one entry for the revoked commitment 0)")

    def spend(p, outpoint, vout, spender, conf=None):
        mark = p.mark()
        p.send("chain-spend %s %d %s%s" % (internal(outpoint), vout, internal(spender),
                                           "" if conf is None else " %d" % conf))
        p.wait_for(r"lwatch-test-chain-spend vout=%d" % vout, start=mark, timeout=10)
        time.sleep(0.3)
        return mark

    # 15a. Locked, with the key store: the breach answered from the file -----
    # This run has no chain port (--no-chain): nobody watches (rev2nd203 M-1),
    # and the status says so; the injected reports still check the penalty's
    # bytes, and that nothing counts as sent. The real chain path (the poll,
    # the watches, the broadcast reaching a node, the rebroadcast every
    # block) is program_locked_regtest's.
    lk = start_member("member-ch-locked", locked=True)
    st = lk.wait_for(r"lwatch state=(\S+) reason=(\S+) channels=(\d+) entries=(\d+) file_count=\d+ record_count=\d+ "
                     r"file=(\S+) newer=(\d)", timeout=20)
    check(st is not None and st.groups() == ("nobody_locked", "no_chain", "1", "1", "ok", "0"),
          "15: locked with no chain port: nobody watches, reason no_chain; the file read: one channel, one entry (%s)" %
          ((st.groups() if st else None),))
    check(lk.count(r"wallet state=unlocked") == 0 and lk.count(r"chan-resumed") == 0,
          "15: the wallet stays locked: no journal read, no channel engine")
    check(lk.count(r"lwatch-watch-outpoint") == 0, "15: no chain port: no watch is asked for")
    # long past the end date: a revoked commitment stays valid until the channel output is spent (D2B-13)
    lk.send("tip 900000")
    lk.wait_for(r"lwatch-test-tip height=900000", timeout=5)
    mark = spend(lk, funding, 0, latest)
    check(lk.count(r"lwatch-penalty", start=mark) == 0 and lk.count(r"test-broadcast-raw", start=mark) == 0,
          "15: the host's latest commitment (not revoked): no penalty while locked")
    # fix round 3: one chain source's verified spend: a made-up spender, nothing; the revoked commitment, its
    # penalties sent and nothing written or pended (no claim, no rebroadcast at the next tip)
    mark = lk.mark()
    lk.send("chain-spend-one %s 0 %s" % (internal(funding), internal("cd" * 32)))
    lk.wait_for(r"lwatch-test-chain-spend-one vout=0", start=mark, timeout=10)
    time.sleep(0.3)
    check(lk.count(r"lwatch-penalty", start=mark) == 0 and lk.count(r"test-broadcast-raw", start=mark) == 0,
          "15: one source, a made-up spender: no penalty")
    mark = lk.mark()
    lk.send("chain-spend-one %s 0 %s" % (internal(funding), internal(revoked)))
    lk.wait_for(r"lwatch-test-chain-spend-one vout=0", start=mark, timeout=10)
    po = lk.wait_for(r"lwatch-penalty-one-source txid=(\w+) sent=(\d)", start=mark, timeout=10)
    time.sleep(0.3)
    check(po is not None and lk.count(r"lwatch-penalty-one-source ", start=mark) == 4 and
          lk.count(r"test-broadcast-raw", start=mark) == 4,
          "15: one source, the revoked commitment: every rung's penalty sent at once")
    check(lk.count(r"lwatch-claim ", start=mark) == 0 and lk.count(r"lwatch-penalty target=", start=mark) == 0,
          "15: ... no claim written and nothing pended on one source's word")
    # fix round 4: told again (the watch's ten-minute telling): every rung sent again, still nothing written
    mark = lk.mark()
    lk.send("chain-spend-one %s 0 %s" % (internal(funding), internal(revoked)))
    lk.wait_for(r"lwatch-test-chain-spend-one vout=0", start=mark, timeout=10)
    time.sleep(0.5)
    check(lk.count(r"lwatch-penalty-one-source ", start=mark) == 4 and
          lk.count(r"test-broadcast-raw", start=mark) == 4 and lk.count(r"lwatch-claim ", start=mark) == 0,
          "15: one source, told again: every rung's penalty sent again, no claim")
    # (nothing pended: the agreed report below writes the claim and pends the penalty, as before)
    mark = spend(lk, funding, 0, revoked)
    pen = lk.wait_for(r"lwatch-penalty target=0 txid=(\w+) spends=(\w+):(\d+) in=(\d+) out=(\d+) fee=(\d+) sent=(\d)",
                      start=mark, timeout=10)
    raw = lk.wait_for(r"test-broadcast-raw len=\d+ hex=([0-9a-f]+)", start=mark, timeout=10)
    claim = lk.wait_for(r"lwatch-claim written=(\d) txid=(\w+) sent=(\d)", start=mark, timeout=10)
    check(pen is not None and raw is not None, "15: locked, past E, the revoked commitment 0 is answered with its penalty")
    check(pen is not None and pen.group(7) == "0" and lk.count(r"broadcast-dropped", start=mark) == 0,
          "15: with no chain port the penalty is reported NOT sent (sent=0), never sent=1 (rev2nd203 M-1)")
    if pen and raw:
        txid, ins, outs, vsize = parse_tx(bytes.fromhex(raw.group(1)))
        vin, vout_v, fee = int(pen.group(4)), int(pen.group(5)), int(pen.group(6))
        check(txid == pen.group(1) == first and ins == [(revoked, int(pen.group(3)))],
              "15: it is the same penalty the unlocked member sent, spending the revoked commitment's output")
        check(outs == [(vout_v, bytes.fromhex(mk["payout"]))] and vin == vout_v + fee and vout_v > 0 and
              fee == -(-CH_PENALTY_RATE * vsize // 1000),
              "15: it pays only the member's payout script: %d of %d sat, fee %d" % (vout_v, vin, fee))
    check(claim is not None and claim.group(1) == "1" and pen is not None and claim.group(2) == pen.group(1),
          "15: the watcher's log holds the claim, written while locked")
    check(lk.count(r"lwatch-penalty target=0 ", start=mark) == 4 and lk.count(r"lwatch-claim ", start=mark) == 1,
          "15: 10.3a: four rungs answer the breach, and one claim names the ladder's rung 0")
    # M-2 (exit.md 5.4): pending until its outpoint is spent; every new tip sends it again
    if pen:
        mark = lk.mark()
        lk.send("tip 900001")
        rb = lk.wait_for(r"lwatch-penalty-rebroadcast txid=(\w+) tip=900001 sent=(\d)", start=mark, timeout=10)
        check(rb is not None and rb.group(1) == pen.group(1),
              "15: M-2: the next block sends the pending penalty again (%s)" % ((rb.groups() if rb else None),))
        check(K_wait(lambda: lk.count(r"lwatch-penalty-rebroadcast txid=\w+ tip=900001 ", start=mark) == 4),
              "15: 10.3a: ... every rung of its ladder (%d)" % lk.count(r"lwatch-penalty-rebroadcast txid=\w+ tip=900001 ", start=mark))
        mark = lk.mark()
        lk.send("tip 900001")
        time.sleep(0.5)
        check(lk.count(r"lwatch-penalty-rebroadcast", start=mark) == 0, "15: M-2: the same tip again: nothing more")
        # rev2nd203 M-R2-1: the same breach reported again (the mempool, then a block): no second
        # penalty, no second claim; sending again is the tips' job
        mark = spend(lk, funding, 0, revoked, 1)
        check(lk.count(r"lwatch-penalty target=", start=mark) == 0 and lk.count(r"lwatch-claim ", start=mark) == 0 and
              lk.count(r"test-broadcast-raw", start=mark) == 0,
              "15: M-R2-1: the breach reported again: no second penalty and no second claim")
        # M-R2-1: seen in a mempool (0 confirmations), then in one block: not yet buried, so a
        # mempool that drops it or a reorganisation that undoes it is answered at the next block
        for conf, tip in ((0, 900002), (1, 900003), (BURIAL - 1, 900004)):
            mark = spend(lk, revoked, int(pen.group(3)), pen.group(1), conf)
            check(lk.wait_for(r"lwatch-penalty-spend txid=%s spender=%s own=1 confirmations=%d buried=0" %
                              (pen.group(1), pen.group(1), conf), start=mark, timeout=10) is not None and
                  lk.count(r"lwatch-penalty-confirmed", start=mark) == 0,
                  "15: M-R2-1: the penalty spending its outpoint with %d confirmation(s) is not yet confirmed" % conf)
            mark = lk.mark()
            lk.send("tip %d" % tip)
            rb = lk.wait_for(r"lwatch-penalty-rebroadcast txid=(\w+) tip=%d sent=(\d)" % tip, start=mark, timeout=10)
            check(rb is not None and rb.group(1) == pen.group(1),
                  "15: M-R2-1: a penalty seen with %d confirmation(s) is still sent at the next block, until it is "
                  "buried (%s)" % (conf, (rb.groups() if rb else None),))
        # another transaction in a mempool takes the outpoint: still sent (it may be evicted, or replaced)
        mark = spend(lk, revoked, int(pen.group(3)), "ef" * 32, 0)
        check(lk.wait_for(r"lwatch-penalty-spend txid=%s spender=%s own=0 confirmations=0 buried=0" %
                          (pen.group(1), "ef" * 32), start=mark, timeout=10) is not None and
              lk.count(r"lwatch-penalty-outpoint-taken", start=mark) == 0,
              "15: M-R2-1: another unconfirmed spender is not the end")
        mark = lk.mark()
        lk.send("tip 900005")
        check(lk.wait_for(r"lwatch-penalty-rebroadcast txid=%s tip=900005" % pen.group(1), start=mark, timeout=10)
              is not None, "15: M-R2-1: ... the penalty is still sent at the next block")
        mark = spend(lk, revoked, int(pen.group(3)), "ef" * 32, BURIAL)
        check(lk.wait_for(r"lwatch-penalty-outpoint-taken txid=%s spender=%s confirmations=%d" %
                          (pen.group(1), "ef" * 32, BURIAL), start=mark, timeout=10) is not None,
              "15: M-2: its outpoint spent by another transaction, buried: reported, nothing left to send")
        mark = lk.mark()
        lk.send("tip 900006")
        lk.wait_for(r"lwatch-test-tip height=900006", start=mark, timeout=5)
        time.sleep(0.3)
        check(lk.count(r"lwatch-penalty-rebroadcast", start=mark) == 0, "15: M-2: and no rebroadcast after it")
    lk.stop()
    check(lk.find(r"lwatch stopped channels=1 pending=0 rebroadcasts=20")[1] is not None,
          "15: the watcher stops with nothing pending, after five sends again of the four rungs")

    # 15b. The loss with the watcher off: no key store, nobody watches -------
    off = start_member("member-ch-locked-off", locked=True, store=False)
    st = off.wait_for(r"lwatch state=(\S+) reason=(\S+)", timeout=20)
    check(st is not None and st.groups() == ("nobody_locked", "no_key_store"),
          "15: without a key store the locked status says nobody watches, no_key_store")
    mark = off.mark()   # nothing reads the report: no watcher runs
    off.send("chain-spend %s 0 %s" % (internal(funding), internal(revoked)))
    time.sleep(1.0)
    check(off.count(r"lwatch-penalty", start=mark) == 0 and off.count(r"test-broadcast-raw", start=mark) == 0,
          "15: the loss: the revoked commitment on chain while locked gets no penalty; the host keeps "
          "the channel's to_local after its delay")
    off.stop()

    # 15c. A short file (cut back to its header): used for what it holds, said -
    keep = open(pfile, "rb").read()
    with open(pfile, "wb") as f:
        f.write(keep[:97])   # the 97-byte header alone (E13p)
    sh = start_member("member-ch-locked-short", locked=True)
    st = sh.wait_for(r"lwatch state=(\S+) reason=(\S+) channels=(\d+) entries=(\d+) file_count=(\d+) "
                     r"record_count=(\d+) file=(\S+)", timeout=20)
    check(st is not None and st.groups() == ("nobody_locked", "no_chain", "0", "0", "0", "1", "short"),
          "15: a file shorter than the store record's count: read as short, record count 1 (%s)" %
          ((st.groups() if st else None),))
    sh.stop()

    # 15d. Unlocked: the journal's entry appended to the short file; the
    # claim recorded in the journal as written while locked (rev2nd203 M-6),
    # a fact only once the chain shows its penalty -----------------------------
    un = start_member("member-ch-unlocked")
    check(un.wait_for(r"pfile-merged from=journal added=1 kept_file_only=0 count=1 was=0", timeout=20) is not None and
          un.wait_for(r"pfile state=ok count=1 record_count=1 journal=1$", timeout=20) is not None,
          "15: the unlocked start appends the journal's entry to the short file: state ok, count 1")
    ld = un.wait_for(r"lwatch-claim-loaded kind=1 n=0 penalty=(\w+) written_while_locked=1 chain_checked=0 "
                     r"shown=reported_while_locked_not_checked", timeout=20)
    check(ld is not None and pen is not None and ld.group(1) == pen.group(1),
          "15: at unlock the claim is shown as reported while locked, not yet checked")
    rec = un.wait_for(r"node-log chan-lwclaim-recorded channel=%s n=0 penalty=(\w+) written_while_locked=1 "
                      r"chain_checked=0 shown=reported_while_locked_not_checked" % chan[:16], timeout=20)
    given = un.wait_for(r"lwatch-claims-given n=1 batches=(\d+) log_reset=1", timeout=20)
    ready = un.wait_for(r"ready incarnation", timeout=20)
    conn = un.wait_for(r"connected peer=", timeout=20)
    check(rec is not None and pen is not None and rec.group(1) == pen.group(1) and given is not None and
          given.group(1) == "1",
          "15: M-6: the node records the claim in the journal (one batch), written_while_locked, not checked")
    def line_of(p, pattern):
        rx = re.compile(pattern)
        with p.cv:
            return next((i for i, l in enumerate(p.lines) if rx.search(l)), None)
    gl, cl = line_of(un, r"lwatch-claims-given n=1 "), line_of(un, r"connected peer=")
    check(given is not None and conn is not None and gl is not None and cl is not None and gl < cl,
          "15: M-6: recorded before the host is contacted (8.7.4 rule 6) (lines %s, %s)" % (gl, cl))
    un.stop()
    # the next start: the log was started again; the journal still holds the claim, unchecked
    un2 = start_member("member-ch-unlocked-2")
    rs = un2.wait_for(r"node-log chan-lwclaim-resumed channel=%s n=0 penalty=(\w+) written_while_locked=1 "
                      r"chain_checked=0" % chan[:16], timeout=20)
    un2.wait_for(r"ready incarnation", timeout=20)
    check(rs is not None and pen is not None and rs.group(1) == pen.group(1) and
          un2.count(r"lwatch-claim-loaded") == 0,
          "15: M-6: the claim comes back from the journal (not the log, which was started again)")
    if pen:
        mark = un2.mark()
        # the penalty's outpoint spent by something else: still not a fact
        un2.send("chain-spend %s %s %s 1" % (internal(revoked), pen.group(3), "cd" * 32))
        check(un2.wait_for(r"chan-lwclaim-unproven channel=%s n=0" % chan[:16], start=mark, timeout=10) is not None and
              un2.count(r"chan-lwclaim-checked", start=mark) == 0, "15: another spender proves nothing")
        # C486 (2): the claim's outpoint is watched until the claim is checked, whatever frees the
        # node's own penalty first. The breach answered by the node, then its penalty's input spent
        # 6 deep (CHP_BURY) by another transaction: the penalty is done and forgotten, but its slot is
        # kept for the claim, never unwatched while the claim is unchecked (fail closed)
        unw = r"unwatch txid=%s vout=%s tx=0" % (internal(revoked), pen.group(3))
        mark = un2.mark()
        un2.send("chain-spend %s 0 %s 1" % (internal(funding), internal(revoked)))
        own = un2.wait_for(r"node-log chan-penalty channel=%s target=0 txid=(\w+) spends=\w+:(\d+)" % chan[:16],
                           start=mark, timeout=10)
        check(own is not None and own.group(1) == pen.group(1) and own.group(2) == pen.group(3),
              "15: C486: the unlocked node answers the breach with the penalty the claim names")
        mark = un2.mark()
        un2.send("chain-spend %s %s %s 6" % (internal(revoked), pen.group(3), "cd" * 32))
        done = un2.wait_for(r"node-log chan-penalty-done channel=%s target=0 by=other" % chan[:16], start=mark, timeout=10)
        kept = un2.wait_for(r"node-log chan-watch-kept channel=%s why=unchecked_claim" % chan[:16], start=mark, timeout=10)
        time.sleep(0.3)
        check(done is not None and kept is not None and un2.count(unw, start=mark) == 0 and
              un2.count(r"chan-lwclaim-checked", start=mark) == 0,
              "15: C486: the penalty buried 6 deep (by another spender) before the claim is checked: its "
              "outpoint stays watched for the claim (no unwatch)")
        # qrstack M-1: the breach replaced (the host's latest commitment takes the funding output, buried
        # CHP_BURY deep), then the revoked commitment back: the claim's slot is kept through the replacement,
        # and the breach comes back with no watch refused (the claims' slots are counted apart from the
        # penalties', so a claim that may never be proven takes no slot a live penalty needs)
        mark = un2.mark()
        un2.send("chain-spend %s 0 %s 6" % (internal(funding), internal(latest)))
        dropped = un2.wait_for(r"node-log chan-breach-dropped channel=%s" % chan[:16], start=mark, timeout=10)
        time.sleep(0.3)
        check(dropped is not None and un2.count(unw, start=mark) == 0 and un2.count(r"chan-watch-cap", start=mark) == 0,
              "15: qrstack M-1: the breach replaced and buried: dropped, the claim's outpoint still watched")
        mark = un2.mark()
        un2.send("chain-spend %s 0 %s 1" % (internal(funding), internal(revoked)))
        back = un2.wait_for(r"node-log chan-penalty channel=%s target=0 txid=(\w+) spends=\w+:(\d+)" % chan[:16],
                            start=mark, timeout=10)
        time.sleep(0.5)
        check(back is not None and back.group(1) == pen.group(1) and back.group(2) == pen.group(3) and
              un2.count(r"chan-watch-cap", start=mark) == 0 and un2.count(unw, start=mark) == 0,
              "15: qrstack M-1: ... then the breach again: its penalty sent again (the claim's), no watch refused, "
              "the claim's outpoint still watched")
        # back to the state before: the penalty's input taken 6 deep by the other spender, the slot kept for the claim
        mark = un2.mark()
        un2.send("chain-spend %s %s %s 6" % (internal(revoked), pen.group(3), "cd" * 32))
        check(un2.wait_for(r"node-log chan-penalty-done channel=%s target=0 by=other" % chan[:16], start=mark,
                           timeout=10) is not None and
              un2.wait_for(r"node-log chan-watch-kept channel=%s why=unchecked_claim" % chan[:16], start=mark,
                           timeout=10) is not None,
              "15: qrstack M-1: taken again by the other spender: done, the outpoint kept for the claim")
        # a reorganisation: the penalty takes the outpoint. The claim is checked, a fact, and only now
        # is the outpoint unwatched (no penalty and no claim waits on it any more)
        mark = un2.mark()
        un2.send("chain-spend %s %s %s 1" % (internal(revoked), pen.group(3), internal(pen.group(1))))
        check(un2.wait_for(r"chan-lwclaim-checked channel=%s n=0 penalty=%s written_while_locked=1 chain_checked=1 "
                           r"shown=fact" % (chan[:16], pen.group(1)), start=mark, timeout=10) is not None,
              "15: the chain shows the penalty confirmed, spending what the node's own penalty spends: a fact")
        check(un2.wait_for(unw, start=mark, timeout=10) is not None,
              "15: C486: once the claim is checked, its outpoint's watch is freed")
    no_node_error(un2, "member unlocked after the locked run")
    un2.stop()
    un3 = start_member("member-ch-unlocked-3")
    un3.wait_for(r"ready incarnation", timeout=20)
    time.sleep(0.5)
    check(un3.count(r"chan-lwclaim-resumed") == 0 and un3.count(r"lwatch-claim-loaded") == 0,
          "15: M-6: once a fact, it stays one: the start watches nothing more for it")
    un3.stop()

    # 15e (rev2nd203 H-1). A penalty file NEWER than the journal (storage
    # 8.7.4 rule 4: rollback evidence, kept as watch.gzp.newer, never
    # overwritten by one built from the older journal). Here: a data folder
    # whose journal holds no S3 entry, next to the penalty file holding the
    # host's revoked commitment 0, under the same key store.
    old_dir = os.path.join(work, "member-ch-behind")
    os.makedirs(os.path.join(work, "member-ch-seed-keystore"), exist_ok=True)
    seed = start_member_dir(exe, work, old_dir, "member-ch-behind-0", store="member-ch-seed-keystore")
    seed.wait_for(r"pfile state=", timeout=20)
    seed.stop()
    # the member's own key store (KB, and the record naming the file, count 1) and its penalty file
    shutil.copytree(os.path.join(work, "member-ch-keystore"), os.path.join(work, "member-ch-behind-keystore"))
    shutil.copy(pfile, os.path.join(old_dir, "watch.gzp"))
    bh = start_member_dir(exe, work, old_dir, "member-ch-behind")
    bh.wait_for(r"pfile state=", timeout=20)
    newer = bh.wait_for(r"pfile-newer-than-journal file_only=(\d+) file=(\d+) journal=(\d+) kept=watch.gzp.newer",
                        timeout=5)
    stt = bh.wait_for(r"pfile state=(\S+) count=(\d+) record_count=(\d+) journal=(\d+) journal_behind=1", timeout=5)
    check(newer is not None and newer.groups() == ("1", "1", "0"),
          "15e: the unlocked start finds the file newer than the journal (%s)" % ((newer.groups() if newer else None),))
    check(stt is not None and stt.groups() == ("ok", "1", "1", "0") and bh.count(r"pfile-rebuilt") == 0,
          "15e: ... and keeps its entry: count 1, the store record's count 1, never rewritten from the journal (%s)" %
          ((stt.groups() if stt else None),))
    bh.stop()
    lb = start_member_dir(exe, work, old_dir, "member-ch-behind-locked", locked=True)
    st = lb.wait_for(r"lwatch state=(\S+) reason=(\S+) channels=(\d+) entries=(\d+) file_count=(\d+) "
                     r"record_count=(\d+) file=(\S+) newer=(\d)", timeout=20)
    check(st is not None and int(st.group(4)) == 1,
          "15e: the locked watcher still holds the penalty for the host's revoked commitment 0 after a start "
          "on a journal behind the penalty file (%s)" % ((st.groups() if st else None),))
    check(os.path.exists(os.path.join(old_dir, "watch.gzp.newer")) and st is not None and st.group(8) == "1" and
          st.group(7) == "ok" and st.group(6) == "1",
          "15e: the newer penalty file is kept (watch.gzp.newer), not rewritten from the older journal; the "
          "store record's count is not lowered")
    if st is not None:
        with open(os.path.join(old_dir, "watch.gzp.newer"), "rb") as f:
            check(f.read() == open(pfile, "rb").read(), "15e: watch.gzp.newer is the file as it was found")
    lb.stop()
    # a second unlocked start on the same behind journal: still kept, still behind
    bh2 = start_member_dir(exe, work, old_dir, "member-ch-behind-2")
    stt = bh2.wait_for(r"pfile state=(\S+) count=(\d+) record_count=(\d+) journal=(\d+)( journal_behind=1)?", timeout=20)
    check(stt is not None and stt.groups()[:4] == ("ok", "1", "1", "0") and stt.group(5) is not None,
          "15e: a second start on the behind journal keeps the entry and still reports the journal behind (%s)" %
          ((stt.groups() if stt else None),))
    bh2.stop()


SIGNET_CHAIN = "f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e973988108000000"   # as storage names it
EXIT_REGTEST = None   # the driver that builds a design-2 factory's records (third argument)


def driver_facts(stdout):
    """The held payouts and tree nodes exit_regtest printed; the distribution's (txid, own index, amount)."""
    held = [l.split() for l in stdout.splitlines() if l.startswith("held ")]
    nodes = [l.split() for l in stdout.splitlines() if l.startswith("node ")]
    dist = next(h for h in held if h[3] == "1")   # kind 1: the distribution
    return held, nodes, (dist[5], int(dist[10]), int(dist[12]))


def locked_pays_at_e(lk, case, E, own, ftxid, held, nodes, dist, exits=1):
    """The locked program's watcher loads the bundle's factory and pays the member at E (and not before)."""
    dist_txid, dist_own, dist_amount = dist
    ent = lk.wait_for(r"lwatch-bundle-entry index=0 member=(\d+) end_height=(\d+) payouts=(\d+)", timeout=20)
    # The composite gives the locked program no chain port, so the watcher says nobody watches (rev2nd203 M-1,
    # as in 15e) while its engines still run on the test chain's reports; with a chain port the same start
    # says watcher_locked (program_locked_regtest).
    st = lk.wait_for(r"lwatch state=(\S+) reason=(\S+) .* exits=(\d+) bundle=(\S+)", timeout=20)
    check(ent is not None and ent.groups() == (str(own), str(E), str(len(held))) and st is not None and
          st.groups() == ("nobody_locked", "no_chain", str(exits), "ok"),
          "%s: locked, the watcher loads the bundle's factory: member %d, E %d, its %d held payouts (%s %s)" %
          (case, own, E, len(held), ent.groups() if ent else None, st.groups() if st else None))
    check(lk.count(r"wallet state=unlocked") == 0, "%s: the wallet stays locked" % case)
    watched = set()

    def answer_watches():
        for m in re.finditer(r"lwatch-exit-watch-outpoint txid=([0-9a-f]{64}) vout=(\d+)", "\n".join(list(lk.lines))):
            key = (m.group(1), m.group(2))
            if key not in watched:
                watched.add(key)
                lk.send("wsynced %s %s" % (internal(m.group(1)), m.group(2)))   # display order

    def tip(h):
        bh = "%064x" % (0x1000 + h)
        mark = lk.mark()
        lk.send("tip %d %s" % (h, bh))
        lk.wait_for(r"lwatch-test-tip height=%d" % h, start=mark, timeout=5)
        answer_watches()
        lk.send("synced %d %s" % (h, bh))
        lk.wait_for(r"lwatch-test-synced height=%d" % h, start=mark, timeout=5)
        time.sleep(0.3)
        return mark

    mark = tip(E - 1)
    check(lk.count(r"lwatch-exit-(broadcast|package)", start=mark) == 0 and lk.count(r"test-broadcast-raw", start=mark) == 0,
          "%s: one block before E: nothing sent" % case)
    mark = tip(E)
    # the engine starts at E: it watches the funding output (and the tree), and acts once those are answered
    check(lk.wait_for(r"lwatch-exit-watch-outpoint txid=%s vout=0" % internal(ftxid), start=mark, timeout=10) is not None,
          "%s: at E the watcher's engine watches the funding output" % case)
    quiet = 0
    for _ in range(60):   # each answer may add the next watches of the tree: answer until none are new
        time.sleep(0.3)   # for three rounds running (under load a watch is logged after a short pause)
        before = len(watched)
        answer_watches()
        quiet = quiet + 1 if len(watched) == before else 0
        if quiet >= 3:
            break
    lk.send("synced %d %s" % (E, "%064x" % (0x1000 + E)))
    par = lk.wait_for(r"lwatch-exit-package-parent txid=(\w+)", start=mark, timeout=10)
    raw = lk.wait_for(r"test-broadcast-raw len=\d+ hex=([0-9a-f]+)", start=mark, timeout=10)
    check(par is not None and par.group(1) == dist_txid,
          "%s: at E the distribution is sent, with its anchor-only child" % case)
    check(raw is not None, "%s: the distribution's bytes are broadcast" % case)
    if raw:
        txid, ins, outs, _ = parse_tx(bytes.fromhex(raw.group(1)))
        values = [v for v, _ in outs]
        check(txid == dist_txid and ins == [(ftxid, 0)] and values == [201143, 201142, 201142, 201142, 240] and
              values[dist_own] == 201142 == dist_amount and 804835 - sum(values) == 26,
              "%s: it spends the funding output and pays the four members 201,143 + 3 x 201,142, anchor 240, "
              "fee 26; member %d's output holds 201,142 (%s)" % (case, own, values))
    check(all(lk.count(r"lwatch-exit-(broadcast|package-parent) txid=%s" % n[3]) == 0 for n in nodes),
          "%s: never a tree transaction: no root kickoff" % case)
    check(lk.wait_for(r"lwatch-exit-step txid=%s state=4 written_while_locked=1" % dist_txid, start=mark,
                      timeout=10) is not None,
          "%s: its step is saved, as the watcher's own (sent, written while locked)" % case)


def bundle_cases(work, start_member, key_store):
    """Case 16 (DESIGN-2-BUILD W3): the locked program runs W1's payout procedure from the bundle alone."""
    E, own, ftxid = 1000, 1, "ab" * 32
    data = os.path.join(work, "member-ch")
    out = subprocess.run([EXIT_REGTEST, "bundle", "4", "100", ftxid, "0", "804835", str(E), str(own), data, key_store,
                          SIGNET_CHAIN], capture_output=True, text=True)
    check(out.returncode == 0 and "bundle " in out.stdout,
          "16: a design-2 factory's exit_plan and payouts_held written to watch.gzw under the member's KB (%s)" %
          out.stderr.strip())
    if out.returncode != 0:
        return
    held, nodes, dist = driver_facts(out.stdout)
    check(dist[2] == 201142, "16: member 2's share of the distribution is 201,142")
    lk = start_member("member-ch-locked-w3", locked=True)
    locked_pays_at_e(lk, "16", E, own, ftxid, held, nodes, dist)
    lk.stop()


class FakeChainExit:
    """One design-2 factory's member engine (exit_regtest run), its plan and
    payouts set as the node sets them, driven on a chain kept here: what it
    broadcasts is mined at the next height. Collects every record the engine
    saved, by save ("save TYPE BATCH HEX")."""

    def __init__(self, ftxid, E, own):
        self.p = subprocess.Popen([EXIT_REGTEST, "run", "4", "100", ftxid, "0", "804835", str(E), str(own)],
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.saves, self.facts = {}, ""
        self.watch_out, self.watch_tx = set(), set()
        self.mined, self.spends, self.pool = {}, {}, []
        self.ended, self.tip = None, 0
        self.handle(self.read(facts=True))

    def read(self, facts=False):
        acts = []
        while True:
            line = self.p.stdout.readline()
            if not line:
                raise RuntimeError("exit_regtest stopped")
            w = line.split()
            if w == ["end"]:
                return acts
            if w[0] in ("B", "node", "held", "funding"):
                self.facts += line
            else:
                acts.append(w)

    def cmd(self, line):
        self.p.stdin.write(line + "\n")
        self.p.stdin.flush()
        return self.read()

    def handle(self, acts):
        queue = []
        for w in acts:
            if w[0] == "save":
                self.saves.setdefault(int(w[2]), []).append((int(w[1], 16), w[3]))
            elif w[0] == "ended":
                self.ended = int(w[1])
            elif w[0] == "watch":
                self.watch_out.add((w[1], int(w[2])))
                queue += self.report_out(w[1], int(w[2])) + ["wsynced %s %s" % (w[1], w[2])]
            elif w[0] == "watchtx":
                self.watch_tx.add(w[1])
                queue += self.report_tx(w[1]) + ["wsyncedtx %s" % w[1]]
            elif w[0] == "unwatch":
                self.watch_out.discard((w[1], int(w[2])))
                self.watch_tx.discard(w[1])
            elif w[0] in ("broadcast", "package"):
                for raw in w[1:]:
                    txid, ins, _, _ = parse_tx(bytes.fromhex(raw))
                    if txid not in self.mined and all(t != txid for t, _ in self.pool):
                        self.pool.append((txid, ins))
                    queue.append("result %s ok" % txid)
        for q in queue:
            self.handle(self.cmd(q))

    def report_out(self, txid, vout):
        s = self.spends.get((txid, vout))
        return ["spent %s %d %s %d %d" % (txid, vout, s[0], s[1], self.tip - s[1] + 1)] if s else []

    def report_tx(self, txid):
        h = self.mined.get(txid)
        return ["txconf %s %d %d" % (txid, h, self.tip - h + 1)] if h else []

    def block(self, h):
        for txid, ins in self.pool:
            self.mined[txid] = h
            for op in ins:
                self.spends[op] = (txid, h)
        self.pool, self.tip = [], h
        bh = "%064x" % (0x2000 + h)
        self.handle(self.cmd("tip %d %s" % (h, bh)))
        for op in sorted(self.watch_out):
            for q in self.report_out(*op):
                self.handle(self.cmd(q))
        for t in sorted(self.watch_tx):
            for q in self.report_tx(t):
                self.handle(self.cmd(q))
        self.handle(self.cmd("synced %d %s" % (h, bh)))

    def run_to_end(self, E, blocks=80):
        for h in range(E, E + blocks):
            self.block(h)
            if self.ended is not None:
                break
        return self.ended

    def quit(self):
        self.p.stdin.write("quit\n")
        self.p.stdin.flush()
        self.p.wait(timeout=30)


def append_batches(exe, work, logs, key_store, waves, first=0):
    """The factories' saved records into the stopped member's journal through
    --test-append-batch, as the node would have saved them: wave after wave
    (a wave's exits end before the next wave's plans, so the node never holds
    more live plans than it can), in a wave one batch per save index (each
    factory's k-th save in batch k)."""
    ok = True
    for w, factories in enumerate(waves, first):
        ok = append_wave(exe, work, logs, key_store, factories, w) and ok
    return ok


def append_wave(exe, work, logs, key_store, factories, w):
    n = max(len(f.saves) for f in factories)
    ok = True
    for k in range(n):
        recs = b""
        count = 0
        for f in factories:
            for t, hx in f.saves.get(k, []):
                b = bytes.fromhex(hx)
                recs += struct.pack(">II", t, len(b)) + b
                count += 1
        if not count:
            continue
        p = Proc("member-ch-append-%d-%d" % (w, k), [exe, "--data-dir", os.path.join(work, "member-ch"), "--role", "member",
                                             "--name", "memberch", "--no-chain", "--no-interface",
                                             "--test-key-store", key_store, "--test-append-batch", recs.hex()], logs)
        m = p.wait_for(r"test-append-batch records=(\d+) status=(\d+)", timeout=60)
        ok = ok and m is not None and m.groups() == (str(count), "0")
        p.p.wait(timeout=30)
    return ok


def many_factories_cases(exe, work, logs, start_member, key_store, breach, first):
    """Case 17 (quick read of #207, H1 and M1). The member's journal holds the
    exit records of 17 design-2 factories: 16 whose exits ended (paid by the
    distribution, as the engine saved them) and one live, with its payouts
    held. An unlocked start must still run (penalties, exits): the bundle
    holds the live factory alone, by each of its two attempts, written by the
    program from its journal.
    Locked, the program pays that factory at E from the bundle it wrote."""
    E_DONE, E, own, ftxid = 700, 1000, 1, "cd" * 32
    done = []
    for k in range(16):
        f = FakeChainExit(("%02x" % (0x40 + k)) * 32, E_DONE, own)
        how = f.run_to_end(E_DONE)
        f.quit()
        done.append((f, how))
    check(all(how == 11 for _, how in done),
          "17: 16 factories' exits end paid by the distribution (ended 11), as the engine saved them (%s)" %
          sorted(set(how for _, how in done)))
    live = FakeChainExit(ftxid, E, own)
    live.quit()
    held, nodes, dist = driver_facts(live.facts)
    check(sorted(t for recs in live.saves.values() for t, _ in recs) == [0x00070002, 0x0007001a],
          "17: the live factory: its exit_plan and payouts_held, nothing started")
    # a later attempt of the same lobby, completed by the member too (d2-open.md 6.4): the same scope, its own funding
    # and E. The start takes both, and the bundle has an entry for each: either can be the one that is funded.
    later = FakeChainExit("ce" * 32, E + 500, own)
    later.quit()

    def scope_of(x):
        return next(iter(x.saves.values()))[0][1][:2 * (1 + 1 + 32)]   # field 0, 32 bytes: the record's first
    was, now = scope_of(later)[4:], scope_of(live)[4:]
    check(len(was) == len(now) == 64, "17: the two attempts' records name their scope first")
    later.saves = {k: [(t, hx.replace(was, now, 1)) for t, hx in v] for k, v in later.saves.items()}
    bundle = os.path.join(work, "member-ch", "watch.gzw")
    if os.path.exists(bundle):
        os.remove(bundle)   # case 16's, written by the driver: this one the program must write
    check(append_batches(exe, work, logs, key_store, [[f for f, _ in done[:8]], [f for f, _ in done[8:]], [live], [later]]),
          "17: the 17 factories' records saved into the member's journal, one of them with two attempts")

    un = start_member("member-ch-17")
    bw = un.wait_for(r"bundle-written factories=(\d+) counter=(\d+)", timeout=20)
    check(un.count(r"fatal") == 0 and un.count(r"penalty-file-failed") == 0 and
          un.wait_for(r"pfile state=ok", timeout=20) is not None,
          "17: with 17 factories in the journal the unlocked start runs (no fatal, the penalty file ok)")
    check(bw is not None and bw.group(1) == "2" and un.count(r"bundle-entry-refused") == 0,
          "17: the program writes the bundle itself, with both attempts of the live factory (ended ones left out) (%s)" %
          (bw.groups() if bw else None,))
    again = breach(un, "17 factories", entry=False)
    check(first is not None and again is not None and again[0] == first, "17: the unlocked member still sends the penalty")
    no_node_error(un, "member with 17 factories")
    un.stop()

    lk = start_member("member-ch-locked-17", locked=True)
    locked_pays_at_e(lk, "17", E, own, ftxid, held, nodes, dist, exits=2)
    lk.stop()
    bundle_rollback_cases(bundle, start_member, exe, key_store)
    retired_attempt_cases(exe, work, logs, key_store, start_member, later, driver_facts(later.facts)[0], held, E, own)


def locked_api_status(exe, data_dir, key_store):
    """The local API's status of a locked member on data_dir (its interface on a free port; no host is reached)."""
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    run = tempfile.mkdtemp(prefix="gzp-api-")
    args = ([exe, "--data-dir", data_dir, "--role", "member", "--name", "memberch", "--no-chain",
                        "--interface-port", str(port), "--connect",
                        "0279be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798@127.0.0.1:1",
                        "--test-commands", "--test-key-store", key_store, "--test-stay-locked"])
    p = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                         env=dict(os.environ, XDG_RUNTIME_DIR=run))
    body = None
    try:
        for _ in range(60):
            time.sleep(0.5)
            try:
                c = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
                c.request("GET", "/api/v1/status", None, {"Host": "127.0.0.1:%d" % port, "Sec-Fetch-Site": "same-origin",
                                                         "Sec-Fetch-Mode": "cors", "Sec-Fetch-Dest": "empty"})
                r = c.getresponse()
                data = r.read()
                c.close()
                if r.status == 200:
                    body = json.loads(data)
                    break
            except OSError:
                continue
    finally:
        p.send_signal(signal.SIGTERM)
        try:
            p.wait(15)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
        shutil.rmtree(run, ignore_errors=True)
    return body


def retired_attempt_cases(exe, work, logs, key_store, start_member, later, later_held, held, E, own):
    """Case 17c (rev439f M-1): an attempt leaves the bundle when its channel's index is retired (channel_index in
    state 3: its funding is Dead), and only then, and only that attempt. The other one, the live factory's, stays: a
    locked wallet is still paid by it at E."""
    leaf = bytes.fromhex(internal(next(h for h in later_held if h[3] == "3")[7]))   # kind 3, the channel payout: what it spends
    scope = bytes.fromhex(next(iter(later.saves.values()))[0][1])[2:34]

    class Index:
        """The attempt's channel_index in one state, as one save (journal.md 9.2; a member's)."""
        def __init__(self, state):
            rec = b"".join(struct.pack("BB", f, len(v)) + v for f, v in (
                (2, leaf), (4, struct.pack(">I", 1)), (6, struct.pack(">I", 200)), (8, b"\x02"), (10, scope), (12, b"\x5e" * 32),
                (14, struct.pack(">I", 0)), (18, bytes([state])), (20, b"\x02")))
            self.saves = {0: [(0x0005001c, rec.hex())]}

    def factories(name):
        un = start_member(name)
        bw = un.wait_for(r"bundle-written factories=(\d+) counter=(\d+)", timeout=20)
        ok = un.wait_for(r"pfile state=ok", timeout=20) is not None and un.count(r"fatal") == 0
        no_node_error(un, name)
        un.stop()
        return int(bw.group(1)) if bw and ok else None

    check(append_batches(exe, work, logs, key_store, [[Index(2)]], first=10), "17c: the attempt's channel index, used, on record")
    n = factories("member-ch-17c-used")
    check(n == 2, "17c: a channel in use: both attempts stay in the bundle (%s)" % n)     # kills bun-retired-any-state
    check(append_batches(exe, work, logs, key_store, [[Index(3)]], first=11), "17c: the same index, retired, on record")
    n = factories("member-ch-17c-retired")
    check(n == 1, "17c: retired: that attempt leaves the bundle, the other stays (%s)" % n)   # kills bun-retired-kept, bun-retired-any-channel
    lk = start_member("member-ch-locked-17c", locked=True)
    ent = lk.wait_for(r"lwatch-bundle-entry index=0 member=(\d+) end_height=(\d+) payouts=(\d+)", timeout=20)
    check(ent is not None and ent.groups() == (str(own), str(E), str(len(held))) and
          lk.count(r"lwatch-bundle-entry index=\d+ member=") == 1,
          "17c: locked, the live factory's payouts are the ones kept (%s)" % (ent.groups() if ent else None,))
    lk.stop()


def bundle_rollback_cases(bundle, start_member, exe, key_store):
    """Case 17b (rev207b M-3, M-4, L-3): an older copy of the bundle, a damaged one and a missing one are
    refused; the locked status says nobody watches (bundle_refused) with something to take out, so the
    person is told nothing will pay at E (the at_risk headline); the penalties still run. An unlocked start
    over a damaged bundle keeps it aside and goes on from the highest counter seen."""
    def locked_state(name):
        lk = start_member(name, locked=True)
        bs = lk.wait_for(r"lwatch-bundle state=(\S+)(?: reason=(\S+) counter=(\d+) seen=(\d+))?", timeout=20)
        st = lk.wait_for(r"lwatch state=(\S+) reason=(\S+) .* exits=(\d+) bundle=(\S+) take_out=(\d)", timeout=20)
        ents = lk.count(r"lwatch-bundle-entry index=\d+ member=")
        lk.stop()
        return (bs.groups() if bs else None), (st.groups() if st else None), ents

    def unlocked_write(name):
        un = start_member(name)
        bw = un.wait_for(r"bundle-written factories=(\d+) counter=(\d+)", timeout=20)
        un.stop()
        return (int(bw.group(1)), int(bw.group(2))) if bw else None

    older = open(bundle, "rb").read()
    first = unlocked_write("member-ch-17b-unlocked")
    check(first is not None and first[0] == 2, "17b: an unlocked start writes the bundle again, a higher counter (%s)" %
          (first,))
    newer = open(bundle, "rb").read()
    # the rollback probe: the older copy put back while locked
    with open(bundle, "wb") as f:
        f.write(older)
    bs, st, ents = locked_state("member-ch-locked-17b-older")
    check(bs is not None and bs[0] == "none" and bs[1] == "bundle_refused" and first is not None and
          int(bs[2]) == first[1] - 1 and int(bs[3]) == first[1],
          "17b: M-3: the older copy (counter %s) is refused: the store record has seen %s (%s)" %
          (first[1] - 1 if first else None, first[1] if first else None, bs))
    check(ents == 0 and st is not None and st == ("nobody_locked", "bundle_refused", "0", "bundle_refused", "1"),
          "17b: M-4: no factory of it runs; the status says nobody watches, bundle_refused, something to take "
          "out (the at_risk headline: nothing pays at E) (%s)" % (st,))
    # damaged: one bit of the sealed bytes
    bad = bytearray(newer)
    bad[len(bad) // 2] ^= 1
    with open(bundle, "wb") as f:
        f.write(bytes(bad))
    bs, st, ents = locked_state("member-ch-locked-17b-damaged")
    check(bs is not None and bs[1] == "bundle_damaged" and ents == 0 and st is not None and
          st == ("nobody_locked", "bundle_refused", "0", "bundle_damaged", "1"),
          "17b: M-4: a damaged bundle: nobody watches, bundle_refused, something to take out (%s %s)" % (bs, st))
    # what the person reads: the local API's locked status (local-api.md 4.7)
    api = locked_api_status(exe, os.path.dirname(bundle), key_store)
    w = (api or {}).get("watching", {})
    check(api is not None and api.get("wallet") == "locked" and w.get("state") == "nobody_locked" and
          w.get("reason") == "bundle_refused" and w.get("headline") == {"code": "nobody_watching_at_risk", "tier": "at_risk"},
          "17b: M-4: the local API says nobody watches, bundle_refused, headline nobody_watching_at_risk (at_risk): "
          "nothing will pay at E (%s)" % (w,))
    # missing, after one was written
    os.remove(bundle)
    bs, st, ents = locked_state("member-ch-locked-17b-missing")
    check(bs is not None and bs[1] == "bundle_missing" and st is not None and
          st == ("nobody_locked", "bundle_refused", "0", "bundle_missing", "1"),
          "17b: M-4: the bundle gone after one was written: nobody watches, bundle_refused, something to take "
          "out (%s %s)" % (bs, st))
    # L-3: an unlocked start over a damaged bundle keeps it aside and goes on from the highest counter
    with open(bundle, "wb") as f:
        f.write(bytes(bad))
    again = unlocked_write("member-ch-17b-unlocked-2")
    check(again is not None and first is not None and again == (2, first[1] + 1) and
          open(bundle + ".bad", "rb").read() == bytes(bad),
          "17b: L-3: the damaged bundle kept as watch.gzw.bad, the new one at counter %s (%s)" %
          (first[1] + 1 if first else None, again))
    bs, st, ents = locked_state("member-ch-locked-17b-again")
    check(ents == 2 and st is not None and st == ("nobody_locked", "no_chain", "2", "ok", "0"),
          "17b: the new bundle runs again locked: both attempts load, nothing refused (%s)" % (st,))


def main():
    global EXIT_REGTEST
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    EXIT_REGTEST = os.path.abspath(sys.argv[3]) if len(sys.argv) > 3 and sys.argv[3] != "--rule-off" else None
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    procs = []
    if sys.argv[3:] == ["--rule-off", "28"]:
        # the program built with rule 28 off (gazpacho-test-off28): the channel cases alone
        try:
            channel_cases(exe, work, logs, procs, rule_off=28)
        finally:
            kill_all(procs)
        return check.result("composite_off28", logs)
    try:
        # 1. two engines -------------------------------------------------------
        h = host(exe, work, logs, "host-1")
        procs.append(h)
        k = h.wait_for(r"host key=([0-9a-f]{66})")
        m = h.wait_for(r"listening address=127\.0\.0\.1:(\d+)")
        if not (k and m):
            check(False, "the host starts")
            return check.result("composite", logs)
        hkey, port = k.group(1), m.group(1)
        mem = member(exe, work, logs, "member-1", hkey, port, "--test-pings", "3", "--test-ping-ms", "50")
        procs.append(mem)
        check(mem.wait_for(r"pings-done peer=%s n=3" % peer_id(hkey), timeout=30) is not None,
              "1: both engines answer the member's pings")
        check(mem.count(r"pong peer=.* area=0x7e57") >= 3 and mem.count(r"pong peer=.* area=0x7e58") >= 3,
              "1: replies come from each engine")
        for a in (A, B):
            h.send(cmd(TE_TIMER, area(a), (12, struct.pack(">I", 200))))
        check(h.wait_for(r"node-log test-timer area=0x7e57 id=1") is not None and
              h.wait_for(r"node-log test-timer area=0x7e58 id=1") is not None, "1: each engine's timer id 1 fires")
        time.sleep(0.5)
        check(h.count(r"test-timer area=0x7e57 id=1") == 1 and h.count(r"test-timer area=0x7e58 id=1") == 1,
              "1: each fires once, into its own engine")

        # 4. drops and hellos (member and host running) -------------------------
        mark = mem.mark()
        scope = bytes([0x44]) * 32
        mkey = mem.wait_for(r"member key=([0-9a-f]{66})").group(1)
        h.send(cmd(TE_SEND, (12, bytes.fromhex(mkey)), (14, struct.pack(">H", 28)), (16, scope),
                   (18, tlv((2, b"\0"), (4, b"\0"), (6, b"\0" * 4), (8, b"\0\0"), (10, b"\0\0")))))
        check(mem.wait_for(r"node-log drop why=no-slot kind=28", start=mark, timeout=10) is not None,
              "4: a lobby kind for a scope with no slot is dropped and counted on the member")
        check(mem.count(r"disconnected", start=mark) == 0, "4: ... and the connection is kept")
        mark = mem.mark()
        hmark = h.mark()
        unknown = bytes([0x55]) * 32
        for _ in range(30):
            mem.send(cmd(TE_SEND, (12, bytes.fromhex(hkey)), (14, struct.pack(">H", 16)), (16, unknown), (18, b"")))
        time.sleep(1.5)
        answers = mem.count(r"node-log drop why=no-slot kind=28", start=mark)
        check(answers == 1, "4: 30 hellos for an unknown scope within a second get one lobby state 0 (%d)" % answers)
        mp = peer_id(mkey)
        check(h.wait_for(r"disconnect peer=%s why=1 connected=1" % mp, start=hmark, timeout=10) is not None,
              "4: at the twentieth ignored hello the host refuses the member (DISCONNECT refused)")
        check(mem.wait_for(r"warning conn=\d+ text=.*refused", start=mark, timeout=10) is not None and
              mem.wait_for(r"disconnected peer=%s" % peer_id(hkey), start=mark, timeout=10) is not None,
              "4: ... the member gets the transport's warning and the connection closes")
        time.sleep(0.5)
        ignored = h.count(r"drop why=hello-limit", start=hmark)
        check(ignored == 20, "4: exactly twenty ignored hellos are counted; nothing after the close reaches the "
                             "node part as a hello (%d)" % ignored)
        check(mem.wait_for(r"connected peer=%s" % peer_id(hkey), start=mem.index_of(r"disconnected peer=", start=mark) or mark,
                           timeout=10) is not None, "4: the member's CONNECT stands: it connects again")
        no_node_error(mem, "member")

        # 8. CONNECT targets the program cannot reach ---------------------------
        mark = mem.mark()
        other = bytes.fromhex("02" + "ab" * 32)
        for addr in (b"not-an-address", b"127.0.0.1", b"127.0.0.1:0", b"host.example:9735"):
            mem.send(cmd(TE_CONNECT, (12, other), (14, addr)))
        res = wait_results(mem, mark, 4)
        check(res == [(400, "bad_address")] * 4,
              "8: a CONNECT address that is not host:port, numeric, is refused to the person (%s)" % res)
        mark = mem.mark()
        mem.send(cmd(TE_CONNECT, (12, other), (14, b"999.999.999.999:9735")))
        res = wait_results(mem, mark, 1)
        check(res == [(200, "-")], "8: an address of the right form is taken (%s)" % res)
        check(mem.wait_for(r"connect-failed why=\S+ host=%s count=2" % peer_id(other.hex()), start=mark,
                           timeout=10) is not None,
              "8: the resolver refuses it: a counted failure, tried again with backoff")
        check(mem.count(r"fatal", start=mark) == 0, "8: ... never fatal")



        # 5. slot generations ---------------------------------------------------
        hmark = h.mark()
        s1, s2 = bytes([1]) * 32, bytes([2]) * 32
        h.send(cmd(SLOT_OPEN, (12, s1), (14, b"\x01"), (20, struct.pack(">I", 1500))))
        h.send(cmd(SLOT_CLOSE, (12, s1)))
        h.send(cmd(SLOT_OPEN, (12, s2), (14, b"\x01"), (20, struct.pack(">I", 300))))
        check(h.wait_for(r"node-log slot-timer gen=2", start=hmark, timeout=5) is not None,
              "5: the second slot's timer fires into it")
        time.sleep(2.0)
        check(h.count(r"slot-timer gen=1", start=hmark) == 0, "5: the first slot's timer never fires")

        # 6. the watch registry -------------------------------------------------
        hmark = h.mark()
        txid = bytes(range(32))
        h.send(cmd(TE_WATCH, area(A), (12, txid), (14, struct.pack(">I", 1))))
        h.send(cmd(TE_WATCH, area(B), (12, txid), (14, struct.pack(">I", 3))))
        h.send(cmd(TE_WATCH, area(A), (12, txid), (14, struct.pack(">I", 1))))
        deadline = time.time() + 20   # all three answered (one wait for the first was short under load)
        while h.count(r"command-result ", start=hmark) < 3 and time.time() < deadline:
            time.sleep(0.1)
        time.sleep(0.5)
        # Every request is a re-ask, at the largest depth asked so far (7.2;
        # review of #104, N1 and L-4): depth 1, then 3, then A's repeat at 3.
        check(h.count(r"watch-tx txid=%s depth=1" % txid.hex(), start=hmark) == 1 and
              h.count(r"watch-tx txid=%s depth=3" % txid.hex(), start=hmark) == 2,
              "6: one watch, each request issued again, never below the largest depth")
        h.send("chain-tx %s 2" % txid.hex())
        check(h.wait_for(r"test-chain area=0x7e57 .*conf=2", start=hmark, timeout=5) is not None and
              h.wait_for(r"test-chain area=0x7e58 .*conf=2", start=hmark, timeout=5) is not None,
              "6: the report reaches both engines")

        # 9. seventy watches ------------------------------------------------------
        hmark = h.mark()
        for i in range(70):
            h.send(cmd(TE_WATCH, area(A), (12, bytes([0x90, i]) * 16), (14, struct.pack(">I", 1))))
        res = wait_results(h, hmark, 70)
        # Engine A holds one watch already (case 6): fifteen more fit.
        check(res.count((200, "-")) == TE_WATCH_LIMIT - 1 and res.count((409, "too_many_watches")) == 70 - 15,
              "9: an engine's sixteen distinct watches are taken, the rest refused (%d taken)" % res.count((200, "-")))
        no_node_error(h, "host after seventy watches")

        # 10. thirty-three seats on one slot ---------------------------------------
        hmark = h.mark()
        s3 = bytes([3]) * 32
        h.send(cmd(SLOT_OPEN, (12, s3), (14, b"\x01")))
        for i in range(33):
            h.send(cmd(SLOT_SEAT, (12, s3), (14, bytes([2]) + bytes([0x70, i]) * 16)))
        res = wait_results(h, hmark, 34)
        check(res[:33] == [(200, "-")] * 33 and res[33:] == [(409, "too_many_seats")],
              "10: thirty-two seats are taken, the 33rd refused (%s)" % res[30:])
        h.send(cmd(SLOT_CLOSE, (12, s3)))
        no_node_error(h, "host after thirty-three seats")

        # 11. a split message, then a DISCONNECT, in one list -------------------------
        hmark, mark = h.mark(), mem.mark()
        h.send(cmd(TE_SEND, (12, bytes.fromhex(mkey)), (14, struct.pack(">H", 28)), (16, bytes([0x66]) * 32),
                   (18, tlv((2, b"\0"), (4, b"\0"), (6, b"\0" * 4), (8, b"\0\0"), (10, b"\0\0"))),
                   (20, struct.pack(">I", 200000)), (22, b"\x00")))
        check(h.wait_for(r"disconnect peer=%s why=0 connected=1" % mp, start=hmark, timeout=10) is not None,
              "11: the host sends 200,010 bytes of kind 28, then closes the connection (why 0)")
        check(mem.wait_for(r"node-log drop why=no-slot kind=28", start=mark, timeout=15) is not None,
              "11: the member receives the message, put together from its parts: the close sent it first")
        check(mem.wait_for(r"connected peer=%s" % peer_id(hkey), start=mark, timeout=10) is not None,
              "11: and connects again")
        no_node_error(mem, "member after the split message")

        # 2. a hand-off in one batch --------------------------------------------
        hmark = h.mark()
        h.send(cmd(TE_HANDOFF, area(A), (12, struct.pack(">H", B))))
        check(h.wait_for(r"node-log test-handoff taken area=0x7e58", start=hmark, timeout=5) is not None,
              "2: engine B takes the hand-off")
        h.wait_for(r"command-result .*status=200", start=hmark)
        no_node_error(h, "host")
        h.stop()
        mem.stop()
        code, batches = dump(exe, work, "host")
        both = [b for b in batches if 0x7e570006 in b or 0x7e580007 in b]
        check(code == 0 and len(both) == 1 and 0x7e570006 in both[0] and 0x7e580007 in both[0],
              "2: one batch holds both engines' records %s" % both)
        pings = [b for b in batches if 0x7e570001 in b or 0x7e580001 in b]
        check(any(0x7e570001 in b for b in pings) and any(0x7e580001 in b for b in pings),
              "1: each engine's records carry its own area")

        # 2. killed around the hand-off's batch: both or neither ------------------
        for hook in ("--test-crash-after-save", "--test-crash-before-confirm"):
            before = len([b for b in dump(exe, work, "host")[1] if 0x7e570006 in b])
            hx = host(exe, work, logs, "host-crash" + hook[6:], hook, "1")
            procs.append(hx)
            hx.wait_for(r"listening address")
            hx.send(cmd(TE_HANDOFF, area(A), (12, struct.pack(">H", B))))
            code = hx.exit_code(timeout=15)
            check(code == 70 and hx.count(r"test-crash") == 1, "2: %s 1 stops the host (exit %s)" % (hook, code))
            hr = host(exe, work, logs, "host-after" + hook[6:])
            procs.append(hr)
            check(hr.wait_for(r"ready incarnation") is not None, "2: the host starts again after the crash")
            hr.stop()
            b2 = dump(exe, work, "host")[1]
            halves = [(0x7e570006 in b, 0x7e580007 in b) for b in b2 if 0x7e570006 in b or 0x7e580007 in b]
            check(all(x == (True, True) for x in halves) and len(halves) in (before, before + 1),
                  "2: after %s the journal holds both records or neither (%s)" % (hook, halves))
            no_node_error(hr, "host after a crash")

        # 2. the variant that sends between its saves ----------------------------
        before = len([b for b in dump(exe, work, "host")[1] if 0x7e570006 in b])
        hv = host(exe, work, logs, "host-between")
        procs.append(hv)
        hv.wait_for(r"listening address")
        hv.send(cmd(TE_HANDOFF, area(A), (12, struct.pack(">H", B)), (14, b"\x01")))
        check(hv.wait_for(r"node-error engine=0x7e57 status=bug", timeout=10) is not None,
              "2: a send between the saves of a bracket trips the test-build check")
        check(hv.wait_for(r"restart-from-storage after=node-error", timeout=10) is not None and
              hv.wait_for(r"ready incarnation", start=hv.index_of(r"restart-from-storage") or 0) is not None,
              "2: ... fatal for the node: it restarts from storage")
        hv.stop()
        after = len([b for b in dump(exe, work, "host")[1] if 0x7e570006 in b])
        check(after == before, "2: nothing of that step is in the journal")

        # 3. a node error in engine B -------------------------------------------
        he = host(exe, work, logs, "host-error")
        procs.append(he)
        port = he.wait_for(r"listening address=127\.0\.0\.1:(\d+)").group(1)
        he.send(cmd(TE_FAIL, area(B), (12, struct.pack(">I", 1))))
        he.wait_for(r"command-result")
        me = member(exe, work, logs, "member-3", hkey, port, "--test-pings", "3")
        procs.append(me)
        check(he.wait_for(r"node-error engine=0x7e58 status=no-space", timeout=15) is not None,
              "3: engine B's error is a node error naming it")
        check(he.wait_for(r"restart-from-storage after=node-error", timeout=10) is not None,
              "3: the node restarts from storage")
        inc = he.wait_for(r"ready incarnation=(\d+)", start=he.index_of(r"restart-from-storage") or 0)
        rep = me.wait_for(r"test-reply area=0x7e5[78] serial=\d+ incarnation=(\d+)", timeout=20)
        check(inc is not None and rep is not None and int(rep.group(1)) > 1,
              "3: the host's replies carry the incarnation its node was given (%s)" % (rep.group(1) if rep else None))
        he.stop()
        me.stop()
        b3 = dump(exe, work, "host")[1]
        check(not any(t == 0x7e580006 for b in b3 for t in b), "3: nothing of the failed step is in the journal")

        # 7. a storage failure in the middle -------------------------------------
        hs = Proc("host-storage", [exe, "--data-dir", os.path.join(work, "host7"), "--role", "host", "--listen",
                                   "127.0.0.1:0", "--name", "host7", "--no-chain", "--no-interface",
                                   "--test-engines", "2", "--test-commands", "--test-storage-fail-at", "2"],
                  logs, stdin=True)
        procs.append(hs)
        hs.wait_for(r"listening address")
        hs.send(cmd(TE_TIMER, area(A), (12, struct.pack(">I", 1500))))
        hs.send(cmd(TE_HANDOFF, area(A), (12, struct.pack(">H", B))))
        hs.send(cmd(TE_HANDOFF, area(A), (12, struct.pack(">H", B))))
        i_f = hs.index_of(r"fatal why=storage-failed", timeout=10)
        i_r = hs.index_of(r"ready incarnation=2", timeout=10)
        check(i_f is not None and i_r is not None and i_r > i_f and hs.count(r"restart-from-storage") == 1,
              "7: one in-process restart after the storage failure")
        time.sleep(2.0)
        fired = [i for i in range(len(hs.lines)) if "test-timer area" in hs.lines[i]]
        check(all(i > (i_r or 0) for i in fired) and not fired,
              "7: the old incarnation's engine timer never fires into the new node")
        no_node_error(hs, "host with a storage failure")
        hs.stop()

        # 8. across restarts: the target that cannot be reached, and one saved
        #    before the address rule ---------------------------------------------
        hb = host(exe, work, logs, "host-8")
        procs.append(hb)
        port = hb.wait_for(r"listening address=127\.0\.0\.1:(\d+)").group(1)
        mb = member(exe, work, logs, "member-8", hkey, port)
        procs.append(mb)
        check(mb.wait_for(r"ready incarnation") is not None and
              mb.wait_for(r"connect-failed why=\S+ host=%s" % peer_id(other.hex()), timeout=10) is not None,
              "8: after a restart the saved target is issued again: a counted failure, not fatal")
        mb.stop()
        append_batch(os.path.join(work, "member", "journal.standin"),
                     [(0x7e570005, bytes.fromhex("02" + "cd" * 32) + struct.pack(">II", 0, 40) + b"not-an-address")])
        for run_no in (1, 2):
            mc = member(exe, work, logs, "member-8-saved-%d" % run_no, hkey, port)
            procs.append(mc)
            check(mc.wait_for(r"node-log test-connect-skipped area=0x7e57 why=bad-address count=1", timeout=15)
                  is not None and mc.wait_for(r"ready incarnation") is not None,
                  "8: a bad target in storage is passed over with a notice; the start completes (run %d)" % run_no)
            check(mc.wait_for(r"connected peer=%s" % peer_id(hkey), timeout=10) is not None,
                  "8: ... and the good target beside it is connected (run %d)" % run_no)
            check(mc.count(r"fatal") == 0, "8: ... never fatal (run %d)" % run_no)
            no_node_error(mc, "member with a bad saved target")
            mc.stop()
        hb.stop()

        # 12. SET_SEATED reaches the transport ------------------------------------
        hq = Proc("host-seats", [exe, "--data-dir", os.path.join(work, "host12"), "--role", "host", "--listen",
                                 "127.0.0.1:0", "--name", "host12", "--no-chain", "--no-interface",
                                 "--test-engines", "1", "--test-commands", "--test-max-conns", "2"], logs, stdin=True)
        procs.append(hq)
        qk = hq.wait_for(r"host key=([0-9a-f]{66})").group(1)
        qport = hq.wait_for(r"listening address=127\.0\.0\.1:(\d+)").group(1)
        hq.send(cmd(SLOT_OPEN, (12, bytes([0x12]) * 32), (14, b"\x01")))
        seats = {}
        for n in ("seated", "x", "y"):
            p = Proc("m12-" + n, [exe, "--data-dir", os.path.join(work, "m12-" + n), "--role", "member", "--name", n,
                                  "--no-chain", "--no-interface", "--reconnect-ms", "200",
                                  "--connect", "%s@127.0.0.1:%s" % (qk, qport)], logs)
            procs.append(p)
            seats[n] = (p, p.wait_for(r"member key=([0-9a-f]{66})").group(1))
            check(hq.wait_for(r"connected peer=%s" % peer_id(seats[n][1]), timeout=15) is not None,
                  "12: member %s connects" % n)
            if n == "seated":
                hq.send(cmd(SLOT_SEAT, (12, bytes([0x12]) * 32), (14, bytes.fromhex(seats[n][1]))))
                hq.wait_for(r"seated key=\S+ seated=1", timeout=10)
        time.sleep(1.5)
        sk = seats["seated"][1]
        check(not any("closed conn=" in l and ("key=" + sk) in l for l in hq.lines) and
              seats["seated"][0].count(r"disconnected peer=") == 0,
              "12: the seated member is never evicted for a newcomer")
        xk = seats["x"][1]
        check(any("closed conn=" in l and "evict" in l and ("key=" + xk) in l for l in hq.lines),
              "12: an unseated one is (the transport has the seat)")
        no_node_error(hq, "host with two connections")
        for p, _ in seats.values():
            p.stop()
        hq.stop()

        # 13 to 19. channels, payments, row 234 -----------------------------------------------------------
        channel_cases(exe, work, logs, procs)
    finally:
        kill_all(procs)
    return check.result("composite", logs)


if __name__ == "__main__":
    sys.exit(main())
