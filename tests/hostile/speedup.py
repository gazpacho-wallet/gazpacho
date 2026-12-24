#!/usr/bin/env python3
"""A stuck funding and Speed up through the local API (spec/local-api.md 15.7.1;
spec/safety-rule.md H16; the job speedup, D-speedup-n), on a real Bitcoin Core
regtest node behind the Esplora look-alike. Every party is a separate
gazpacho-test process; the host and member m1 run their local API.

    python3 -I speedup.py PATH_TO_GAZPACHO_TEST WORK_DIR CASE [BITCOIN_BIN_DIR]

Exits 77 (skipped) without bitcoind. The node mines nothing below 0.2 sat/vB
(-blockmintxfee), so a funding at the owner's test rate of 0.1 sat/vB is stuck
on its own; payments to the parties go at 1 sat/vB. The look-alike's estimate
is 1 sat/vB.

THE RULE under test: the funding's txid never changes once members signed; the
only speed-up is a child on the host's change, and a second speed-up replaces
the child, never the funding.

Cases (one ctest each, label "hostile"):
  speedup   The funding is stuck below the block floor. The host's lobby shows
            it waiting and stuck, with its rate against the estimate; m1's lobby
            shows "waiting" with the same funding txid and no speed_up, and m1's
            speed-up calls are answered 403 host_only. An absurd rate is refused
            fee_above_ceiling, one the funding already pays rate_not_higher. The
            host runs with --test-crash-before-child-send: the confirm keeps child
            C1 on disk and the program exits before sending it; restarted, it
            sends the same C1 (same txid) with its funding. C1 lifts the two to
            0.15 sat/vB, still under the floor: still stuck. A second Speed up
            (0.3 sat/vB) replaces C1 by C2 (C1 leaves the mempool, C2 spends the
            same change); the funding and C2 are mined in the next block, the
            funding's txid the one every member watched. Everyone goes Live; every
            member's planned exit starts with the same root kickoff; with the host
            gone, m1 leaves alone and that root kickoff confirms spending the
            funding's output 0: a member's pre-signed exit is valid on chain.
  speedup_refusals
            1. The host runs with --test-speedup-replace: its Speed up offers the
               core's gate a replacement of the funding (its input spent back, as
               an RBF bump would); the gate refuses it: 409 speed_up_refused
               (replaces_funding), nothing sent, the funding the only spend of its
               input. 2. A funding with no change (--speed-up-output never, a coin
               that leaves none): speed_up says none with the owner's warning, and
               the preview is answered no_speed_up_handle (no_change) with the
               blocks left: the honest refusal. m1 still reads "waiting".
Every process is checked for no node-error, repair or fatal line.
"""
import http.client
import json
import os
import re
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "program"))
from gzp_harness import Checks, cmd, kill_all, TEST_PASSPHRASE  # noqa: E402
import lobby  # noqa: E402
import slice1  # noqa: E402
from lobby import started, free_port  # noqa: E402

check = Checks()
lobby.check = check
slice1.check = check
TICK = ("--test-sign-tick-ms", "100")
BLOCK_FLOOR = 200          # sat/kvB: the node mines nothing below it
PAY_RATE = 1               # sat/vB, the miner's payments to the parties


class ApiWorld(slice1.ChainWorld):
    """ChainWorld with the local API on for the host and for m1."""

    def __init__(self, exe, work, name, rt):
        super().__init__(exe, work, name, rt)
        self.ports = {"host": free_port(), "m1": free_port()}

    def args(self, who, role):
        a = super().args(who, role)
        if who in self.ports:
            a[a.index("--no-interface")] = "--interface-port"
            a.insert(a.index("--interface-port") + 1, str(self.ports[who]))
        return a


class Api:
    def __init__(self, port):
        self.port, self.session = port, None

    def call(self, method, path, body=None):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=60)
        h = {"Host": "127.0.0.1:%d" % self.port, "Sec-Fetch-Site": "same-origin", "Sec-Fetch-Mode": "cors",
             "Sec-Fetch-Dest": "empty"}
        if method != "GET":
            h["Origin"] = "http://127.0.0.1:%d" % self.port
        if self.session:
            h["X-Gazpacho-Session"] = self.session
        data = None
        if body is not None:
            data = json.dumps(body)
            h["Content-Type"] = "application/json"
        try:
            c.request(method, "/api/v1" + path, data, h)
            r = c.getresponse()
            raw = r.read()
        except (OSError, http.client.HTTPException) as e:
            c.close()
            return 0, {"error": str(e)}
        c.close()
        try:
            return r.status, json.loads(raw) if raw else None
        except ValueError:
            return r.status, None

    def pcall(self, method, path, body):
        st, j = 0, None
        for _ in range(5):
            st, j = self.call(method, path, body)
            ra = ((j or {}).get("params") or {}).get("retry_after_s")
            if st != 429 or ra is None:
                return st, j
            time.sleep(ra + 0.1)
        return st, j

    def sign_in(self):
        for _ in range(60):
            st, j = self.pcall("POST", "/session", {"passphrase": TEST_PASSPHRASE})
            if st == 200:
                self.session = j.get("session")
                return True
            time.sleep(1)
        return False

    def fresh(self):
        st, _ = self.pcall("POST", "/session/fresh", {"passphrase": TEST_PASSPHRASE})
        return st == 200


def code(j):
    return (j or {}).get("code")


def params(j):
    return (j or {}).get("params") or {}


def wait(cond, timeout, step=0.5):
    end = time.time() + timeout
    while time.time() < end:
        v = cond()
        if v:
            return v
        time.sleep(step)
    return None


def in_mempool(rt, txid):
    try:
        rt.cli("getmempoolentry", txid)
        return True
    except RuntimeError:
        return False


def to_funding(w, rt, name, coin_sat, *host_args):
    """A host paid one coin, with its API, and three AUTO members (m1 with its API), signed: (h, ms, t) or None."""
    addr = w.host_address()
    if not check(addr is not None, "%s: the host's first receive address" % name):
        return None
    rt.pay(addr, coin_sat, fee_rate=PAY_RATE)
    h = w.host(*(list(host_args) + list(TICK)))
    if not check(started(h) and w.hkey is not None, "%s: the host starts on regtest" % name):
        return None
    check(h.wait_for(r"wallet-coins count=1 total_sat=%d" % coin_sat, timeout=60) is not None,
          "%s: the host's wallet port finds its coin of %d sat" % (name, coin_sat))
    t = slice1.Terms(w.hkey, 900)
    w.open(h, t)
    check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=20) is not None, "%s: the lobby opens" % name)
    ms = [w.member(n, "--member-signing", "auto", *TICK) for n in ("m1", "m2", "m3")]
    check(all(started(m) for m in ms), "%s: three members start" % name)
    for m in ms:
        w.join(m, t)
    if not check(slice1.state(h, t, "host", slice1.FUNDING, timeout=240), "%s: the round is signed" % name):
        return None
    return h, ms, t


def lobby_ids(h, m1):
    hl = h.wait_for(r"view kind=3 id=(lob_[0-9a-f]+)", timeout=30)
    ml = m1.wait_for(r"view kind=2 id=(lob_[0-9a-f]+)", timeout=30)
    return (hl.group(1) if hl else None), (ml.group(1) if ml else None)


def funding_of(rt, h, t):
    """The funding's txid in the node's order, once the node has it."""
    f = slice1.funding_txid(h, t)
    if not f:
        return None
    tx = wait(lambda: slice1.chain_tx(rt, f), 30)
    return tx["txid"] if tx else None


def host_lobby(api, lob):
    st, j = api.call("GET", "/host/lobbies/" + lob)
    return j if st == 200 else {}


def speed_up(api, lob, rate, rid):
    """Preview then confirm at `rate`, with a fresh sign-in: (preview status, preview, confirm status, confirm)."""
    st, pv = api.call("POST", "/host/lobbies/%s/speed-up/preview" % lob, {"fee_rate_sat_per_kvb": rate})
    if st != 200:
        return st, pv, None, None
    api.fresh()
    cs, cj = api.call("POST", "/host/lobbies/%s/speed-up" % lob,
                      {"request_id": rid, "preview_id": pv["preview_id"], "confirm_fee_sat": pv["child_fee_sat"]})
    return st, pv, cs, cj


def spends(rt, txid, prev_txid, vout):
    tx = slice1.chain_tx(rt, txid)
    return bool(tx) and len(tx["vin"]) == 1 and tx["vin"][0]["txid"] == prev_txid and tx["vin"][0]["vout"] == vout


# ---------------------------------------------------------------------------------------------------------------
def case_speedup(exe, work, rt):
    name = "speedup"
    w = ApiWorld(exe, work, "speedup", rt)
    try:
        r = to_funding(w, rt, name, slice1.FUNDED_SAT, "--test-crash-before-child-send")
        if r is None:
            return
        h, ms, t = r
        m1 = ms[0]
        f = funding_of(rt, h, t)
        if not check(f is not None and in_mempool(rt, f), "%s: the funding is in the node's mempool" % name):
            return
        ftx = slice1.chain_tx(rt, f)
        fe = rt.cli("getmempoolentry", f)
        f_fee, f_vs = int(round(fe["fees"]["base"] * 1e8)), fe["vsize"]
        check(f_fee * 1000 < BLOCK_FLOOR * f_vs and len(ftx["vout"]) == 2,
              "%s: the funding pays %d sat for %d vB (0.1 sat/vB), under the block floor, with change" % (name, f_fee, f_vs))
        rt.mine(2)
        check(slice1.chain_tx(rt, f).get("confirmations", 0) == 0, "%s: two blocks later it is still unconfirmed" % name)
        hlob, mlob = lobby_ids(h, m1)
        if not check(hlob is not None and mlob is not None, "%s: the host's and m1's lobby ids (%s, %s)" % (name, hlob, mlob)):
            return
        ha, ma = Api(w.ports["host"]), Api(w.ports["m1"])
        check(h.wait_for(r"interface listening", timeout=60) is not None and ha.sign_in(), "%s: the host's API, signed in" % name)
        check(m1.wait_for(r"interface listening", timeout=60) is not None and ma.sign_in(), "%s: m1's API, signed in" % name)

        # The host's view: waiting, stuck, its rate against the network's.
        def stuck_view():
            j = host_lobby(ha, hlob)
            wt = j.get("waiting") or {}
            return j if wt.get("stuck") and wt.get("waited_blocks", 0) >= 1 else None
        j = wait(stuck_view, 60)
        wt, su = (j or {}).get("waiting") or {}, (j or {}).get("speed_up") or {}
        check(wt.get("funding_txid") == f and wt.get("rate_sat_per_kvb") == f_fee * 1000 // f_vs and
              wt.get("network_rate_sat_per_kvb") == 1000 and wt.get("stuck_rule") == "below_network_rate" and
              wt.get("confirmations") == 0 and wt.get("ends_in_blocks", 0) > 0,
              "%s: the host sees it waiting and stuck: paying %s sat/kvB, the network about %s (%s)"
              % (name, wt.get("rate_sat_per_kvb"), wt.get("network_rate_sat_per_kvb"), wt))
        check(su.get("handle") == "change" and su.get("available") is True and su.get("ceiling_sat_per_kvb") == 1000 and
              su.get("child") is None and su.get("change_sat") == int(round(ftx["vout"][1]["value"] * 1e8)),
              "%s: Speed up is offered on the change, under a ceiling of 1 sat/vB (%s)" % (name, su))

        # A member: the waiting state with the facts, no button, and 403 on the calls.
        st, mj = ma.call("GET", "/lobbies/" + mlob)
        mw = (mj or {}).get("waiting") or {}
        check(st == 200 and mw.get("funding_txid") == f and mw.get("rate_sat_per_kvb") is None and
              "speed_up" not in (mj or {}) and mw.get("ends_in_blocks", 0) > 0,
              "%s: m1 reads 'waiting for the funding' with the same txid and no speed_up (%s)" % (name, mw))
        for path, body in (("/speed-up/preview", {"fee_rate_sat_per_kvb": 300}),
                           ("/speed-up", {"request_id": "MemberTriesSpeedUp01", "preview_id": "pv_x", "confirm_fee_sat": 1})):
            ma.fresh()
            st, e = ma.call("POST", "/host/lobbies/" + mlob + path, body)
            check(st == 403 and code(e) == "host_only", "%s: m1's POST %s is refused 403 host_only (%s %s)" % (name, path, st, e))

        # The ceiling and a rate already paid.
        for rate in (1001, 50000000):
            st, e = ha.call("POST", "/host/lobbies/%s/speed-up/preview" % hlob, {"fee_rate_sat_per_kvb": rate})
            check(st == 400 and code(e) == "fee_above_ceiling" and params(e).get("ceiling_sat_per_kvb") == 1000,
                  "%s: %d sat/kvB is refused fee_above_ceiling (%s %s)" % (name, rate, st, e))
        st, e = ha.call("POST", "/host/lobbies/%s/speed-up/preview" % hlob, {"fee_rate_sat_per_kvb": 100})
        check(st == 409 and code(e) == "rate_not_higher", "%s: 0.1 sat/vB, which it pays, is rate_not_higher (%s)" % (name, e))

        # Crash between building and sending the child.
        mark = h.mark()
        st, pv, cs, cj = speed_up(ha, hlob, 150, "SpeedUpFirstChild001")
        check(st == 200 and pv.get("funding_txid") == f and pv.get("replaces_child_txid") is None and
              pv.get("child_vsize") == 111 and pv.get("child_fee_sat") == (150 * (f_vs + 111) + 999) // 1000 - f_fee,
              "%s: the preview shows the child's cost before anything is sent (%s)" % (name, pv))
        kept = h.wait_for(r"speedup-kept funding=%s child=([0-9a-f]{64})" % f, timeout=30, start=mark)
        crashed = h.wait_for(r"speedup-crash before-send", timeout=30, start=mark)
        check(kept is not None and crashed is not None and cs != 202,
              "%s: the child is kept, then the host exits before sending it (confirm answered %s)" % (name, cs))
        c1 = kept.group(1) if kept else None
        check(wait(lambda: h.p.poll() is not None, 30) is not None, "%s: the host process ended" % name)
        check(c1 is not None and not in_mempool(rt, c1) and in_mempool(rt, f),
              "%s: nothing was sent: C1 is not in the mempool, the funding still is" % name)
        w.ports["host"] = free_port()   # the crashed host's port can still be held for a while
        h = w.host(*TICK)
        # a restart reads the journal again: slower than a first start under the sanitizers
        check(h.wait_for(r"ready incarnation=", timeout=120) is not None and
              h.wait_for(r"speedup-resume children=1", timeout=60) is not None,
              "%s: restarted, the host finds the kept child" % name)
        sent = h.wait_for(r"speedup-sent funding=%s child=%s why=block how=(\S+)" % (f, c1), timeout=90)
        check(sent is not None and sent.group(1) == "package" and wait(lambda: in_mempool(rt, c1), 30),
              "%s: it sends the same C1 with its funding as one package (%s)" % (name, sent.group(0) if sent else None))
        check(spends(rt, c1, f, 1), "%s: C1 spends the funding's change, output 1, only" % name)
        rt.mine(1)
        check(slice1.chain_tx(rt, f).get("confirmations", 0) == 0 and in_mempool(rt, c1),
              "%s: at 0.15 sat/vB the two are still under the floor: still stuck" % name)

        # A second Speed up replaces the child, never the funding.
        ha = Api(w.ports["host"])
        check(h.wait_for(r"interface listening", timeout=60) is not None and ha.sign_in(), "%s: signed in again" % name)
        j = wait(lambda: (host_lobby(ha, hlob).get("speed_up") or {}).get("child"), 60)
        check((j or {}).get("txid") == c1 and (j or {}).get("sent") is True, "%s: speed_up.child names C1 (%s)" % (name, j))
        st, pv, cs, cj = speed_up(ha, hlob, 300, "SpeedUpSecondChild02")
        check(st == 200 and pv.get("replaces_child_txid") == c1, "%s: the second preview replaces C1 (%s)" % (name, pv))
        c2 = (cj or {}).get("child_txid")
        check(cs == 202 and c2 and c2 != c1 and (cj or {}).get("funding_txid") == f and (cj or {}).get("sent") == "package" and
              (cj or {}).get("replaces_child_txid") == c1,
              "%s: 202 with C2, sent with the same funding (%s)" % (name, cj))
        check(c2 is not None and wait(lambda: in_mempool(rt, c2) and not in_mempool(rt, c1), 30) and spends(rt, c2, f, 1),
              "%s: C2 replaced C1 in the mempool, spending the same change" % name)
        st, again = ha.call("POST", "/host/lobbies/%s/speed-up" % hlob,
                            {"request_id": "SpeedUpSecondChild02", "preview_id": pv.get("preview_id", ""),
                             "confirm_fee_sat": pv.get("child_fee_sat", 0)})
        check(st == 202 and (again or {}).get("child_txid") == c2 and (again or {}).get("replayed") is True,
              "%s: the same request id is answered again, replayed (%s %s)" % (name, st, again))
        rt.mine(1)
        fm, cm = slice1.chain_tx(rt, f), slice1.chain_tx(rt, c2)
        check(fm.get("confirmations", 0) == 1 and cm.get("confirmations", 0) == 1 and fm.get("blockhash") == cm.get("blockhash"),
              "%s: the funding and C2 are mined together in the next block" % name)
        check(fm.get("txid") == f and all(m.count(r"watch-tx txid=(?:%s|%s)" % (f, bytes.fromhex(f)[::-1].hex())) for m in ms),
              "%s: the funding's txid never changed: the one every member watched" % name)
        check(slice1.bury(rt, ms + [h], t, timeout=120), "%s: everyone goes Live on that funding" % name)

        # Every member's pre-signed exit still spends the same outpoint: one root kickoff for all, valid on chain.
        roots = {}
        for m in ms:
            s0 = m.wait_for(r"exit-plan-step scope=%s i=0 txid=([0-9a-f]{64})" % t.tag, timeout=60)
            roots[m.name] = s0.group(1) if s0 else None
        check(len(set(roots.values())) == 1 and None not in roots.values(),
              "%s: every member's planned exit starts with the same root kickoff (%s)" % (name, roots))
        root = list(roots.values())[0]
        kill_all([h])
        rt.mine(1)
        time.sleep(2)
        mark = m1.mark()
        m1.send(cmd(0x0701, (12, t.scope)))
        pre = m1.wait_for(r'command-result id=\S* status=200 error=\S* params=\{"preview_id":"([0-9a-f]{32})"', timeout=30,
                          start=mark)
        if check(pre is not None, "%s: m1's leave preview" % name):
            mark = m1.mark()
            m1.send(cmd(0x0702, (12, t.scope), (14, bytes.fromhex(pre.group(1))), (16, struct.pack(">Q", 0))))
            res = m1.wait_for(r"command-result id=\S* status=(\d+)", timeout=30, start=mark)
            check(res is not None and res.group(1) == "202", "%s: m1 leaves alone (202)" % name)

            def root_mined():
                tx = root and slice1.chain_tx(rt, root)
                if tx and tx.get("confirmations", 0) > 0:
                    return tx
                rt.mine(1)
                return None
            rk = wait(root_mined, 300, step=2)
            check(bool(rk) and len(rk["vin"]) == 1 and rk["vin"][0]["txid"] == f and rk["vin"][0]["vout"] == 0,
                  "%s: m1's pre-signed root kickoff confirms, spending the funding's output 0 (%s)"
                  % (name, rk["vin"] if rk else None))
        w.clean(name)
    finally:
        w.stop()
        kill_all(w.procs)


def case_refusals(exe, work, rt):
    name = "refusals 1 (a replacement offered to the gate)"
    w = ApiWorld(exe, work, "replace", rt)
    amount = None
    try:
        r = to_funding(w, rt, name, slice1.FUNDED_SAT, "--test-speedup-replace")
        if r is None:
            return
        h, ms, t = r
        f = funding_of(rt, h, t)
        if not check(f is not None, "%s: the funding is out" % name):
            return
        ftx = slice1.chain_tx(rt, f)
        amount = int(round(ftx["vout"][0]["value"] * 1e8))
        rt.mine(1)
        hlob, _ = lobby_ids(h, ms[0])
        ha = Api(w.ports["host"])
        check(h.wait_for(r"interface listening", timeout=60) is not None and ha.sign_in(), "%s: signed in" % name)
        wait(lambda: (host_lobby(ha, hlob).get("waiting") or {}).get("waited_blocks", 0) >= 1, 60)
        mark = h.mark()
        st, pv, cs, cj = speed_up(ha, hlob, 300, "SpeedUpReplaceTry001")
        check(st == 200, "%s: the preview is the ordinary one (%s)" % (name, pv))
        check(cs == 409 and code(cj) == "speed_up_refused" and params(cj).get("reason") == "replaces_funding",
              "%s: the core's gate refuses it: 409 speed_up_refused, replaces_funding (%s %s)" % (name, cs, cj))
        check(h.wait_for(r"speedup-refused why=replaces_funding cand=[0-9a-f]{64} funding=%s" % f, timeout=10, start=mark)
              is not None and not h.count(r"speedup-kept") and not h.count(r"speedup-sent"),
              "%s: logged, and nothing kept or sent" % name)
        vin = ftx["vin"][0]
        sp = rt.cli("gettxspendingprevout", json.dumps([{"txid": vin["txid"], "vout": vin["vout"]}]))
        check(sp and sp[0].get("spendingtxid") == f and in_mempool(rt, f),
              "%s: the funding is still the only spend of its input; its txid unchanged" % name)
        j = host_lobby(ha, hlob)
        check((j.get("speed_up") or {}).get("child") is None, "%s: no child kept" % name)
        w.clean(name)
    finally:
        w.stop()
        kill_all(w.procs)
    if amount is None:
        return
    name = "refusals 2 (no change: the honest refusal)"
    w = ApiWorld(exe, work, "nochange", rt)
    try:
        # 0.3 sat/vB with one input and one output (111 vB) pays 34; 100 over the amount leaves no change
        r = to_funding(w, rt, name, amount + 100, "--speed-up-output", "never", "--test-funding-rate", "300")
        if r is None:
            return
        h, ms, t = r
        f = funding_of(rt, h, t)
        ftx = slice1.chain_tx(rt, f) if f else {}
        check(len(ftx.get("vout", [])) == 1, "%s: the funding has one output, the factory's" % name)
        hlob, mlob = lobby_ids(h, ms[0])
        ha, ma = Api(w.ports["host"]), Api(w.ports["m1"])
        check(h.wait_for(r"interface listening", timeout=60) is not None and ha.sign_in(), "%s: host signed in" % name)
        check(ms[0].wait_for(r"interface listening", timeout=60) is not None and ma.sign_in(), "%s: m1 signed in" % name)
        j = wait(lambda: host_lobby(ha, hlob).get("speed_up"), 60) or {}
        check(j.get("handle") == "none" and j.get("available") is False and j.get("unavailable") == "no_speed_up_handle" and
              "can't be sped up" in ((j.get("warning") or {}).get("text") or ""),
              "%s: speed_up says none, with the owner's warning (%s)" % (name, j))
        st, e = ha.call("POST", "/host/lobbies/%s/speed-up/preview" % hlob, {"fee_rate_sat_per_kvb": 600})
        check(st == 409 and code(e) == "no_speed_up_handle" and params(e).get("reason") == "no_change" and
              params(e).get("ends_in_blocks", 0) > 0,
              "%s: the preview is refused no_speed_up_handle (no_change), with the blocks left (%s %s)" % (name, st, e))
        st, mj = ma.call("GET", "/lobbies/" + mlob)
        check(st == 200 and ((mj or {}).get("waiting") or {}).get("funding_txid") == f,
              "%s: m1 still reads 'waiting' with the facts" % name)
        w.clean(name)
    finally:
        w.stop()
        kill_all(w.procs)


CASES = {"speedup": case_speedup, "speedup_refusals": case_refusals}


def main():
    exe, work = sys.argv[1], sys.argv[2]
    case = sys.argv[3] if len(sys.argv) > 3 else ""
    bindir = sys.argv[4] if len(sys.argv) > 4 else os.environ.get("GZ_BITCOIN_BIN", "")
    if case not in CASES:
        print("usage: speedup.py EXE WORK {%s} [BITCOIN_BIN_DIR]" % "|".join(CASES))
        return 2
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = slice1.Regtest(bindir, work, extra=("-blockmintxfee=%.8f" % (BLOCK_FLOOR / 1e8),))
    try:
        CASES[case](exe, work, rt)
    finally:
        rt.stop()
    return check.result("hostile_" + case, work)


if __name__ == "__main__":
    sys.exit(main())
