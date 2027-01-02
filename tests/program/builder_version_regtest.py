#!/usr/bin/env python3
"""program_builder_version_regtest (spec/journal.md 9.4; docs/design-2026-12/SOLO-SWITCHES.md 9; THREAT-MODEL-2 HH-50):
one wallet with two live factories, started again when the record of one of them is damaged.

    python3 -I builder_version_regtest.py PATH_TO_GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR]

A host and three members on a regtest node of their own make two factories through the local API (slice1_life.py's
steps). Member m1 then stops, and its data folder is copied four times:

  1. As it is, with no tree_profile: both factories load, nothing is locked, no notice (row a: the folder every build has
     written so far for such a factory).
  2. A tree_profile for factory B with a version above this program's (3), which newer software wrote: the program starts
     (the owner's rule, D-chat-72). The log names factory B and what becomes of it, and no other; GET /status shows the
     notice factory_exit_only with the factory's id and funding, in plain parameters; factory A is as before; nothing is
     left by itself.
  3. A tree_profile for factory A that names another tree (profile 2): the same for A, with B as before. The person's own
     leave-alone then takes A out: its transactions confirm, the notice goes when its exit has ended, B goes on, and the
     batches the folder held are there byte for byte.
  4. The folder of step 2 again: the leave-alone of B takes it out in the same way.

Exits 77 (skipped) without bitcoind (BITCOIN_BIN_DIR, else GZ_BITCOIN_BIN)."""
import json
import os
import re
import shutil
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import slice1_life as L  # noqa: E402
import composite as C  # noqa: E402
import gzp_harness as G  # noqa: E402
import journal_sparse as JS  # noqa: E402

REC_STATUS, REC_PROFILE = 0x00030006, 0x00030008
PIN = "50f7fa138b437af9b7a10acae8cd65986356810f"   # the builder pin every record so far names


class VersionStart(L.Life):
    def factory(self, host, ms, haddr, name):
        lid = self.open_lobby(host, name)
        mlids = {}
        for k in ms:
            mlids[k] = self.find(ms[k], haddr, name)["id"]
            self.join_ready(ms[k], mlids[k])
        return self.until_live(host, lid, tuple(ms), mlids), mlids["m1"]

    def dump(self, folder):
        return [e for e in G.dump_journal(folder, self.args.program)]

    def folder(self, p, records=()):
        """m1's data folder as it was when it stopped, with `records` saved behind it; its batches."""
        shutil.rmtree(p.data)
        shutil.copytree(self.kept, p.data)
        if records:
            G.LAST_TEST_EXE = self.args.program
            C.append_batch(os.path.join(p.data, "journal.standin"), records)
        return [e for e in self.dump(p.data) if e[0] == "BTCH"]

    def attention(self, p, code):
        st = p.ok("GET", "/status")
        return [a for a in st.get("attention") or [] if a.get("code") == code]

    def run(self):
        self.step("a host and three members, two live factories")
        listen = G.free_port()
        host = self.party("host", "host", ["--listen", "127.0.0.1:%d" % listen, "--max-per-address", "0"])
        self.make_wallet(host)
        self.host_coin(host)
        haddr = "%s@127.0.0.1:%d" % (host.until(r"host key=([0-9a-f]{66})", 60).group(1), listen)
        ms = {}
        for k in ("m1", "m2", "m3"):
            ms[k] = self.party(k, "member", ["--connect", haddr])
            self.make_wallet(ms[k])
            self.set_conditions(ms[k], max_joining_fee_sat=2000)
        txa, lob = self.factory(host, ms, haddr, "Version A")

        def change():
            host.ok("POST", "/wallet/refresh", {}, codes=(202,))
            time.sleep(3)
            return host.ok("GET", "/wallet")["free_sat"] >= 100000
        self.wait(change, "the host's change is free")
        txb, lobb = self.factory(host, ms, haddr, "Version B")
        m1, lobs = ms["m1"], {txa: lob, txb: lobb}
        was_a, wasb = self.factory_of(m1, txa), self.factory_of(m1, txb)
        m1.stop()
        self.kept = os.path.join(self.work, "m1-kept")
        shutil.copytree(m1.data, self.kept)
        with open(os.path.join(self.work, "m1-pass"), "w") as f:
            f.write(self.pw["m1"])
        os.chmod(f.name, 0o600)
        G._PASS_FILE = f.name
        live, held = {}, 0
        for e in self.dump(self.kept):
            for t, b in (e[3] if e[0] == "BTCH" else ()):
                held += t == REC_PROFILE
                if t == REC_STATUS:
                    r = JS.tlv(b)
                    live.setdefault(r[4][::-1].hex(), {}).update(r)   # the first one alone names the output
        self.expect(held == 0 and sorted(live) == sorted((txa, txb)),
                    "m1's journal follows both factories and holds no tree_profile, as every such folder so far (row a)")

        def profile(tx, kind, version):   # a tree_profile as its writer saves it (core/funding/funding.c)
            r = live[tx]
            return [(REC_PROFILE, JS.enc_tlv({2: r[2], 4: r[4] + r[14],
                                              6: bytes([kind]), 8: bytes.fromhex(PIN), 10: struct.pack(">I", version),
                                              12: struct.pack(">I", 200)}))]

        self.step("the folder as it is: both factories load, and nothing is said")
        self.folder(m1)
        m1.start()
        m1.sign_in(self.pw["m1"])
        self.wait(lambda: self.factory_of(m1, txa) and self.factory_of(m1, txb), "m1 lists both factories", 60)
        time.sleep(3)
        self.expect("builder-version" not in m1.text() and not self.attention(m1, "factory_exit_only"),
                    "no word of a builder version, no notice")
        m1.stop()

        for what, tx, kind, version, other, was_other, leave in (
                ("factory B's record says newer software's version: the program starts, and keeps B to its exit",
                 txb, 1, 3, txa, was_a, False),
                ("factory A's record says another tree: the program starts, and keeps A to its exit", txa, 2, 1, txb, wasb, True),
                ("factory B's again, and the person leaves it", txb, 1, 3, None, None, True)):
            self.step(what)
            self.kept_to_exit(m1, tx, live[tx][2][:4].hex(), lobs[tx], profile(tx, kind, version), other, was_other, leave)

    def kept_to_exit(self, m1, tx, scope, lob, records, other, was_other, leave):
        was = self.folder(m1, records)
        m1.start()
        m1.sign_in(self.pw["m1"])
        self.wait(lambda: self.factory_of(m1, tx) and (not other or self.factory_of(m1, other)), "m1 lists its factories", 60)
        m1.until(r"builder-version-mismatch scope=%s kept=exit_only" % scope, 30)
        self.expect(len(re.findall(r"builder-version-\S+ scope=", m1.text())) == 1, "the log names that factory, and no other")
        a = self.wait(lambda: self.attention(m1, "factory_exit_only"), "GET /status shows the notice", 30)
        self.log("  the notice: %s" % json.dumps(a))
        self.expect(len(a) == 1 and a[0].get("tier") == "important" and
                    a[0].get("params") == {"factory_id": lob, "funding_txid": tx},
                    "one notice factory_exit_only, important, with the factory's id (its lobby's, as gate_failed's) and funding, and nothing else")
        time.sleep(8)   # several polls of the chain: nothing begins by itself
        self.expect(not re.search(r"exit-started|gate_failed", m1.text()), "no exit begun by itself")
        if other:
            self.expect("broadcast-queued" not in m1.text(), "and nothing sent")
            now = self.factory_of(m1, other)
            diff = [k for k in ("id", "state", "fingerprint", "tree", "channel", "members") if now.get(k) != was_other.get(k)]
            self.expect(not diff and now["state"] == "live", "the other factory is as it was before, live (not the same: %s)"
                        % {k: (was_other.get(k), now.get(k)) for k in diff})
        if leave:
            fid = self.factory_of(m1, tx)["id"]
            pv = m1.ok("POST", "/factories/%s/leave-alone/preview" % fid, {})
            r = self.kind_a(m1, "POST", "/factories/%s/leave-alone" % fid, {
                "request_id": self.tool.rid(), "preview_id": pv["preview_id"], "confirm": "leave_alone",
                "confirm_amount_sat_estimate": pv["amount_sat_estimate"], "passphrase": self.pw["m1"]})
            self.log("  leave-alone: preview %s, answer %s" % (json.dumps(pv), json.dumps(r)))

            def left():
                self.chain.mine(1)
                return re.search(r"exit_ended", m1.text())
            self.wait(left, "that factory's exit runs to its end")
            sent = set(re.findall(r"chain-broadcast-result txid=(\w+) outcome=accepted package=parent", m1.text()))
            self.expect(len(sent) == pv["blocks"] == 3 and not re.search(r"unexplained", m1.text()),
                        "its three signed transactions went out and were taken (%d)" % len(sent))
            self.wait(lambda: not self.attention(m1, "factory_exit_only"), "the notice is gone once the exit has ended", 30)
            if other:
                now = self.factory_of(m1, other)
                self.expect(now["state"] == "live" and now.get("exit_progress") is None, "the other factory is not left: live")
        m1.stop()
        now = [e for e in self.dump(m1.data) if e[0] == "BTCH"]
        self.expect(len(now) >= len(was) and now[:len(was)] == was, "every batch the folder held is there, byte for byte")
        self.expect(not any(t == REC_PROFILE for e in now[len(was):] for t, _ in e[3]), "no tree_profile was written beside it")


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    program, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    for k in ("GZP_TEST_PASSPHRASE_FILE", "GZP_TEST_KDF_FLOOR"):   # each party makes its wallet itself (slice1_life.py)
        os.environ.pop(k, None)
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir and shutil.which("bitcoind"):
        bindir = os.path.dirname(shutil.which("bitcoind"))
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (GZ_BITCOIN_BIN)")
        return 77
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    run = VersionStart(L.load_tool(), program, work, bindir)
    try:
        run.run()
        run.log("PASS: %d steps" % run.step_no)
        return 0
    except Exception as e:  # noqa: BLE001 - the first failing step is the finding
        run.log("FAILED at step %d (%s): %s" % (run.step_no, run.step_name, e))
        return 1
    finally:
        run.stop()


if __name__ == "__main__":
    sys.exit(main())
