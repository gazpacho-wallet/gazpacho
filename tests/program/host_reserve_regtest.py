#!/usr/bin/env python3
"""program_host_reserve_regtest (spec/terms.md 4.2a "The opt-in host reserve", 9; spec/messages.md 6.3 record 10;
docs/design-2026-12/SPARE-LIQUIDITY.md 6): the member's setting over the real programs, on and off.

    python3 -I host_reserve_regtest.py PATH_TO_GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR]

A host and three members, each a separate gazpacho-test process on an empty folder with its own local API, on a
regtest chain of their own, as the life run (slice1_life.py) sets them up. The host opens a design-2 lobby (term 40 = 2,
channels of 100,000 sat at R = 0.1 sat/vB; by a test command, since only test builds may). Everything the members
do is the interface's own calls.

  1. m1 requires a host reserve at 10 sat/vB, m2 does not, m3 does at 212.822 sat/vB.
  2. The lobby as each sees it before joining: m1 the reserve its join will declare, 2,337, the room 100,000 and
     97,663, and that the host is told; m2 none required, the same two rooms; m3 the lobby does not fit, named for its
     reserve (50,001 against at most 50,000), and its join is refused, nothing sent.
  3. m3 lowers its rate to 10 sat/vB: a loosening, refused without its echo. All three join.
  4. After its join m1 plans at 50 sat/vB, then its program is stopped and started again: its lobby still says 2,337
     and it readies again.
  5. The round is signed by all three: the host seats a member with a reserve as any other.
  6. The journals: m1's and m3's saved joins carry record 10 = 2,337 and the host's seats the same value (field 26);
     m2's join carries no record at all, and its seat no field 26: the bytes of before the setting.

The channel's opening between separate programs is not in this build (the host holds a design-2 round's results back,
d2-open.md 13): from the seat to accept_channel record 34 and the member's own limit, tests/node/chan_terms.h.
Exits 77 (skipped) without bitcoind (BITCOIN_BIN_DIR, else GZ_BITCOIN_BIN).
"""
import json
import os
import re
import shutil
import socket
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gzp_harness as H  # noqa: E402
import lobby  # noqa: E402
import slice1  # noqa: E402
import slice1_life  # noqa: E402
from d2_ready_regtest import design2, fields  # noqa: E402
from lobby import parse_tlv  # noqa: E402
from slice1_life import Failed, Life, load_tool  # noqa: E402

REC_SEAT, REC_JOINED = 0x00010006, 0x0001000e
RESERVE = 2337           # C_leaf at 10 sat/vB: ceil(10 x 235) less the 13 sat the payout pays itself
slice1_life.FUND_SAT = slice1.FUNDED_SAT    # the coin a lobby of these channels needs
TOO_HIGH = 212822        # sat/kvB: the first planning rate whose reserve, 50,001, passes half of 100,000


class Run(Life):
    def lobby_of(self, m, scope8):
        """The member's lobby whose fingerprint begins as the terms' scope: the row a query found, or its seat."""
        for x in m.ok("GET", "/lobbies?show=all&sort=fit")["items"]:
            full = m.ok("GET", "/lobbies/" + x["id"])
            if scope8 in json.dumps(full):
                return full
        return None

    def seen(self, m, haddr, tag):
        q = m.ok("POST", "/discovery/query", {"host": haddr})
        self.wait(lambda: m.ok("GET", "/discovery/queries/" + q["query_id"]).get("state") not in
                  ("pending", "asking", "running", None), "%s: the query by address ends" % m.name, 120)
        return self.wait(lambda: self.lobby_of(m, tag), "%s: the lobby after the query" % m.name, 60)

    def journal(self, p):
        H._PASS_FILE = os.path.join(self.priv, p.name + ".pass")
        with open(H._PASS_FILE, "w") as f:
            f.write(self.pw[p.name])
        os.chmod(H._PASS_FILE, 0o600)
        return [r for e in H.dump_journal(p.data, self.args.program) if e[0] == "BTCH" for r in e[3]]

    def sign_in(self, p):
        self.wait(lambda: p.call("GET", "/status")[0] in (200, 401, 423), "%s: answers after its start" % p.name, 60)
        p.sign_in(self.pw[p.name])

    def ready_again(self, m, lid):
        """A restarted member's keys are locked, so its seat is out of the count until the person unlocks (14.3)."""
        self.kind_a(m, "PUT", "/lobbies/%s/ready" % lid,
                    {"request_id": self.tool.rid(), "ready": True, "passphrase": self.pw[m.name],
                     "seen_current_digest": m.ok("GET", "/lobbies/" + lid)["terms"]["current"]["digest"]})
        self.wait(lambda: m.ok("GET", "/lobbies/" + lid)["you"]["seat"] == "ready", "%s: ready again" % m.name, 60)
        self.log("  ok: %s: ready again, at the reserve it joined with" % m.name)

    def run(self):
        self.step("the programs, their wallets and conditions")
        s = socket.socket()
        s.bind(("127.0.0.1", 0))
        listen = s.getsockname()[1]
        s.close()
        host = self.party("host", "host", ["--listen", "127.0.0.1:%d" % listen, "--max-per-address", "0", "--test-commands"])
        self.make_wallet(host)
        hkey = host.until(r"host key=([0-9a-f]{66})", 60).group(1)
        haddr = "%s@127.0.0.1:%d" % (hkey, listen)
        ms = {k: self.party(k, "member", ["--connect", haddr]) for k in ("m1", "m2", "m3")}
        for m in ms.values():
            self.make_wallet(m)
            got = m.ok("GET", "/conditions")["conditions"]
            self.expect(got.get("require_host_reserve") is False, "%s: no host reserve required by default" % m.name)
        self.set_conditions(ms["m1"], require_host_reserve=True, planning_feerate=10000)
        self.set_conditions(ms["m3"], require_host_reserve=True, planning_feerate=TOO_HIGH)
        st, j = ms["m2"].call("PUT", "/conditions", {"conditions": {"require_host_reserve": 1}, "based_on_version": 0,
                                                     "preset": "custom", "confirm_loosens": []})
        self.expect(st in (400, 422) and "require_host_reserve" in json.dumps(j),
                    "a setting that is not on or off is refused, named (%d)" % st)

        self.step("a design-2 lobby, as each member sees it before joining")
        self.host_coin(host)
        t = design2(slice1.Terms(hkey, 1800))
        host.proc.stdin.write(lobby.cmd(lobby.OPEN, (12, t.outer), (14, t.current), (16, bytes([1]))) + "\n")
        host.proc.stdin.flush()
        host.until(r"slot-opened scope=%s .*role=host" % t.tag, 60)
        scope = t.scope.hex()
        lo = {k: self.seen(m, haddr, scope[:16]) for k, m in ms.items()}
        for k, required in (("m1", True), ("m2", False)):
            e = lo[k].get("exit_cost") or {}
            self.expect(e.get("host_reserve_required") is required and e.get("host_reserve_sat") == (RESERVE if required else 0),
                        "%s: host reserve %s" % (k, "2,337" if required else "none"))
            self.expect(e.get("receiving_room_sat") == 100000 and e.get("receiving_room_with_reserve_sat") == 97663 and
                        e.get("end_date_own_leaf_sat") == RESERVE and e.get("end_date_shared_sat") is not None and
                        e.get("leave_now_sat") == 15306, "%s: C_leaf, C_factory, leaving alone and both rooms" % k)
            self.expect(("The host is told that you require it" in json.dumps(e.get("plain"))) is required,
                        "%s: %s" % (k, "told that the host learns of it" if required else "nothing said to the host"))
        rows = [r for r in (lo["m3"].get("fit") or {}).get("rows") or [] if r.get("term") == "host_reserve_sat"]
        self.expect(len(rows) == 1 and rows[0]["yours"] == 50001 and rows[0]["offered"] == 50000 and
                    "more than half your receiving room" in rows[0].get("plain", ""),
                    "m3: the lobby does not fit, for its reserve alone: %s" % json.dumps(rows or lo["m3"].get("fit")))
        st, j = ms["m3"].call("POST", "/lobbies/%s/join" % lo["m3"]["id"],
                              {"request_id": self.tool.rid(), "ready": True, "passphrase": self.pw["m3"],
                               "seen_current_digest": lo["m3"]["terms"]["current"]["digest"]})
        self.expect(st == 409 and (j or {}).get("code") == "conditions_not_met", "m3: its join is refused, 409 (%d)" % st)

        self.step("three joins")
        c = ms["m3"].ok("GET", "/conditions")
        cond = dict(c["conditions"], planning_feerate=10000)
        self.kind_a(ms["m3"], "POST", "/session/fresh", {"passphrase": self.pw["m3"]})
        st, j = ms["m3"].call("PUT", "/conditions", {"conditions": cond, "based_on_version": c["version"], "preset": "custom",
                                                    "confirm_loosens": []})
        self.expect(st == 409 and (j or {}).get("code") == "confirm_mismatch",
                    "m3: a lower planning rate shrinks the reserve: a loosening, not saved without its echo")
        self.set_conditions(ms["m3"], planning_feerate=10000)
        self.seen(ms["m3"], haddr, scope[:16])      # a lobby only seen is judged when it is asked for: asked again
        self.wait(lambda: ((self.lobby_of(ms["m3"], scope[:16]) or {}).get("fit") or {}).get("class") == "fits",
                  "m3: the lobby fits now", 60)
        self.join_ready(ms["m1"], lo["m1"]["id"])

        self.step("the rate changed after the join, and a restart")
        def reserve_of(m):
            return ((self.lobby_of(m, scope[:16]) or {}).get("exit_cost") or {}).get("host_reserve_sat")
        self.set_conditions(ms["m1"], planning_feerate=50000)
        self.expect(reserve_of(ms["m1"]) == RESERVE, "m1: its seat's reserve is still 2,337, though it plans at 50 sat/vB now")
        ms["m1"].stop()
        ms["m1"].start()
        self.sign_in(ms["m1"])
        self.wait(lambda: reserve_of(ms["m1"]) == RESERVE, "m1: and after a restart", 60)
        self.log("  ok: m1: and after a restart")
        self.ready_again(ms["m1"], lo["m1"]["id"])

        self.step("the round")
        self.join_ready(ms["m2"], lo["m2"]["id"])
        self.join_ready(ms["m3"], lo["m3"]["id"])
        self.set_conditions(ms["m2"], require_host_reserve=True)        # after its join: this seat has none
        e = (self.lobby_of(ms["m2"], scope[:16]) or {}).get("exit_cost") or {}
        self.expect(e.get("host_reserve_after_join") is True and e.get("host_reserve_required") is False and
                    e.get("host_reserve_sat") == 0 and "before you required a host reserve" in json.dumps(e.get("plain")),
                    "m2: required after its join: its seat has none, and it is told so")
        host.until(r"sign-begin scope=%s .*members=3" % t.tag, 180)
        held = host.until(r"release-held commit0 scope=%s .* missing=(\d+)" % t.tag, 300)
        self.expect(int(held.group(1)) == 0b1110, "every member, with a reserve or without, signed the host's round")
        self.expect(not re.search(r"node-error|fatal", "\n".join(p.text() for p in self.parties.values())), "no program error")

        self.step("the journals")
        for p in self.parties.values():
            p.stop()
        keys = {}
        for k, m in ms.items():
            joined = [f for f in (fields(r[1]) for r in self.journal(m) if r[0] == REC_JOINED) if f.get(2) == t.scope]
            self.expect(len(joined) >= 1, "%s: its join is saved" % k)
            for f in joined:
                recs = parse_tlv(f[4][38:])        # after the envelope's header
                want = [] if k == "m2" else [(10, RESERVE.to_bytes(8, "big"))]
                self.expect(recs == want, "%s: the join's records are %s" % (k, "none" if k == "m2" else "record 10 = 2,337"))
        for r in self.journal(host):
            f = fields(r[1]) if r[0] == REC_SEAT else {}
            if f.get(2) == t.scope:
                keys.setdefault(f[4], set()).add(f.get(26))
        self.expect(len(keys) == 3 and all(len(v) == 1 for v in keys.values()), "host: three seats, each with one value throughout")
        got = sorted(b"" if x is None else x for v in keys.values() for x in v)
        self.expect(got == [b""] + [RESERVE.to_bytes(8, "big")] * 2, "host: two seats with 2,337 and one with no field")


def main():
    program, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir and shutil.which("bitcoind"):
        bindir = os.path.dirname(shutil.which("bitcoind"))
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (GZ_BITCOIN_BIN)")
        return 77
    # CTest gives every program_* test the tests' passphrase file; here each wallet is made through the interface, as
    # a person makes it (slice1_life.py).
    for k in ("GZP_TEST_PASSPHRASE_FILE", "GZP_TEST_KDF_FLOOR"):
        os.environ.pop(k, None)
    if os.path.exists(work):
        shutil.rmtree(work)
    os.makedirs(work)
    run = Run(load_tool(), program, work, bindir)
    try:
        run.run()
        run.log("PASS: the opt-in host reserve through the local API, %d steps" % run.step_no)
        return 0
    except (Failed, Exception) as e:  # noqa: BLE001 - the first failing step is the finding
        run.log("FAILED at step %d (%s): %r" % (run.step_no, run.step_name, e))
        return 1
    finally:
        run.stop()


if __name__ == "__main__":
    sys.exit(main())
