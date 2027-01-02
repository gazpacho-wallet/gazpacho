#!/usr/bin/env python3
"""program_host_notice (messages.md 15.1, local-api.md 11.4): the host says it plans to force a member's exit, and the
member's person is shown it. A host and a member, each its own process, the message over the real transport.

The fault this is for: the transport did not know kind 257 and dropped it without a line; the node's tests hand the
message in above the transport, so none saw it.

The host sends by a test command (CHP_CMD_NOTICE), through the host recovery's own sender: the recovery itself sends
the notice only for a funded solo tree, which no program can make yet.

  1. Before the notice: nothing of it in GET /status.
  2. The notice: the member's line says what the host said, and GET /status holds one item, forcing_announced, tier
     important, with the host's reason and its two heights.
  3. The same words again: still the one item, not made anew. New heights: the item says them.
  4. The host refuses to send a notice that is none (from after by, an unknown reason); a member cannot send one.
  5. A hint and no more: the member's journal and its balance are as before the first notice, a payment passes after
     it, the channel is not stopped and no process says node-error.
  6. The member started again shows nothing until the host says it again (it is not saved; the recovery says it at
     every connection).

Usage: host_notice.py <gazpacho-test> <workdir>"""
import http.client
import json
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import payments_harness as H  # noqa: E402
from gzp_harness import Checks, TEST_PASSPHRASE  # noqa: E402
from lobby import free_port  # noqa: E402

check = Checks()
NOTICE = 0x7e99           # CHP_CMD_NOTICE (core/node/chanpart.c), test builds only
END_OF_LIFE, CHANNEL_FAILED = 0, 1
u32 = lambda v: struct.pack(">I", v)  # noqa: E731


class Factory(H.Factory):
    """The members with their interface on."""

    def interface_args(self, party):
        if party.role == "host":
            return super().interface_args(party)
        party.api, party.session = free_port(), None
        return ["--interface-port", str(party.api)]


def request(m, method, path, body=None):
    c = http.client.HTTPConnection("127.0.0.1", m.api, timeout=60)
    h = {"Host": "127.0.0.1:%d" % m.api, "Sec-Fetch-Site": "same-origin", "Sec-Fetch-Mode": "cors", "Sec-Fetch-Dest": "empty"}
    if method != "GET":
        h.update({"Origin": "http://127.0.0.1:%d" % m.api, "Content-Type": "application/json"})
    if m.session:
        h["X-Gazpacho-Session"] = m.session
    c.request(method, "/api/v1" + path, None if body is None else json.dumps(body), h)
    r = c.getresponse()
    raw = r.read()
    c.close()
    return r.status, json.loads(raw) if raw else None


def shown(m):
    """The forcing_announced items of the member's GET /status, or None if it cannot be read."""
    for _ in range(5):
        if m.session:
            break
        st, j = request(m, "POST", "/session", {"passphrase": TEST_PASSPHRASE})
        m.session = (j or {}).get("session") if st == 200 else None
        if st == 429:   # a passphrase tried too soon after another: the answer says how long to wait
            time.sleep(((j.get("params") or {}).get("retry_after_s") or 1) + 0.1)
    st, j = request(m, "GET", "/status")
    return [a for a in j["attention"] if a["code"] == "forcing_announced"] if st == 200 else None


def wait_shown(m, want, timeout=20):
    """The items once their params' reason and heights are `want`; the last ones read otherwise."""
    end, got = time.time() + timeout, None
    while time.time() < end:
        got = shown(m)
        if got and words(got[0]) == want:
            break
        time.sleep(0.2)
    return got


def journal(f, m):
    """The journal's own lines of the dump (the tool's diagnostics line beside them has counters of its own)."""
    return [x for x in f.dump(m) or [] if x.startswith("journal")]


def words(item):
    p = item.get("params") or {}
    return p.get("why"), p.get("host_says_from_height"), p.get("host_says_by_height")


def notice(f, m, frm, by, why, proc=None):
    """The command's status, and the member's mark before it."""
    mark = m.proc.mark()
    _, r, _ = f._call(proc or f.host.proc, NOTICE, (12, bytes.fromhex(m.chan)), (14, u32(frm)), (16, u32(by)), (18, bytes([why])))
    return (r[0] if r else None), mark


def heard(m, mark, frm, by, why):
    return m.proc.wait_for(r"node-log rec-notice .*from=%d by=%d why=%s" % (frm, by, why), start=mark, timeout=20) is not None


def run(f):
    m1, m2 = f.members["m1"], f.members["m2"]
    f.start(f.host)
    for m in (m1, m2):
        f.start(m)
    if not f.open_channels():
        return
    f.check_money("before the notice")
    check(shown(m1) == [], "1. nothing is announced: %s" % shown(m1))
    before = journal(f, m1)

    st, mark = notice(f, m1, 330000, 330144, END_OF_LIFE)
    check(st == 200, "2. the host sends the notice (%s)" % st)
    check(heard(m1, mark, 330000, 330144, "end_of_life"), "2. the member's node has it and says so")
    got = wait_shown(m1, ("end_of_life", 330000, 330144))
    check(got is not None and len(got) == 1 and words(got[0]) == ("end_of_life", 330000, 330144) and got[0]["tier"] == "important",
          "2. the member's person is shown it: %s" % got)
    check(shown(m2) == [], "2. the other member is shown nothing")

    st, mark = notice(f, m1, 330000, 330144, END_OF_LIFE)
    check(st == 200 and heard(m1, mark, 330000, 330144, "end_of_life"), "3. said again, heard again")
    again = shown(m1)
    check(again == got, "3. and the item is the same one: %s" % again)
    st, mark = notice(f, m1, 330010, 330200, CHANNEL_FAILED)
    got = wait_shown(m1, ("channel_failed", 330010, 330200))
    check(st == 200 and got is not None and len(got) == 1 and words(got[0]) == ("channel_failed", 330010, 330200),
          "3. said with new words, the one item says those: %s" % got)

    check(notice(f, m1, 330200, 330199, END_OF_LIFE)[0] == 400, "4. from after by is not sent")
    check(notice(f, m1, 330000, 330144, 2)[0] == 400, "4. an unknown reason is not sent")
    check(notice(f, m1, 330000, 330144, END_OF_LIFE, proc=m1.proc)[0] == 404, "4. a member sends none")

    check(before and journal(f, m1) == before, "5. the member's journal is as it was (%d lines)" % len(before or []))
    f.check_money("after the notices")
    f.pay("m1", "m2", 100)
    f.check_money("after a payment")

    f.restart_member("m1")
    check(shown(m1) == [], "6. started again, the member shows nothing of it: %s" % shown(m1))
    st, mark = notice(f, m1, 330010, 330200, CHANNEL_FAILED)
    check(st == 200 and heard(m1, mark, 330010, 330200, "channel_failed"), "6. the host says it on the new connection")
    got = wait_shown(m1, ("channel_failed", 330010, 330200))
    check(got is not None and len(got) == 1, "6. and it is shown again: %s" % got)
    f.no_errors("the run")
    for p in [m1, m2, f.host]:
        check(f.stop(p) == 0, "%s stops cleanly" % p.name)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    f = Factory(os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]), check, [("m1", 5000), ("m2", 1000)])
    try:
        run(f)
    finally:
        f.stop_all()
    return check.result("host_notice", f.logs)


if __name__ == "__main__":
    sys.exit(main())
