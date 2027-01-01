#!/usr/bin/env python3
"""program_builder_version_regtest (spec/journal.md 9.4; docs/design-2026-12/SOLO-SWITCHES.md 9; THREAT-MODEL-2 HH-49):
one wallet with two live factories, started again when the record of one of them is damaged.

    python3 -I builder_version_regtest.py PATH_TO_GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR]

A host and three members on a regtest node of their own make two factories through the local API (slice1_life.py's
steps). Member m1 then stops, and its data folder is copied three times:

  1. As it is, with no tree_profile: both factories load, nothing is locked, no notice (row a: the folder every build has
     written so far for such a factory).
  2. A tree_profile for factory A that names another tree (profile 2): the program starts. The log names factory A
     and what becomes of it, and no other; GET /status shows the notice factory_exit_only with the factory's id and
     funding, in plain parameters; the batches the folder held are there byte for byte. Factory B is as before. Factory
     A is not left by itself, and the person's own leave-alone takes it out: its transactions confirm.
  3. A tree_profile for factory B with a version above this program's (3): the whole start is refused. The log
     and the message say that newer software made it and not to restore a backup; GET /status says node_stopped; no
     request goes to the chain for it, nothing is saved but the start's own incarnation; the exit code is 9.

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
EXIT_VERSION = 9   # program/gzp.h GZP_EXIT_VERSION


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
        txb, _ = self.factory(host, ms, haddr, "Version B")
        m1 = ms["m1"]
        ida, idb = self.factory_of(m1, txa)["id"], self.factory_of(m1, txb)["id"]
        wasb = self.factory_of(m1, txb)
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
        sca, scb = live[txa][2][:4].hex(), live[txb][2][:4].hex()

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

        self.step("factory A's record says another tree: the program starts, and keeps A to its exit")
        was = self.folder(m1, profile(txa, 2, 1))
        m1.start()
        m1.sign_in(self.pw["m1"])
        self.wait(lambda: self.factory_of(m1, txa) and self.factory_of(m1, txb), "m1 lists both factories", 60)
        m1.until(r"builder-version-mismatch scope=%s kept=exit_only" % sca, 30)
        self.expect(len(re.findall(r"builder-version-\S+ scope=", m1.text())) == 1, "the log names factory A, and no other")
        a = self.wait(lambda: self.attention(m1, "factory_exit_only"), "GET /status shows the notice", 30)
        self.log("  the notice: %s" % json.dumps(a))
        self.expect(len(a) == 1 and a[0].get("tier") == "important" and
                    a[0].get("params") == {"factory_id": lob, "funding_txid": txa},
                    "one notice factory_exit_only, important, with factory A's id (its lobby's, as gate_failed's) and funding, and nothing else")
        time.sleep(8)   # several polls of the chain: nothing begins by itself
        self.expect(not re.search(r"exit-started|broadcast-queued|gate_failed", m1.text()), "no exit begun and nothing sent by itself")
        nowb = self.factory_of(m1, txb)
        other = [k for k in ("id", "state", "fingerprint", "tree", "channel", "members") if nowb.get(k) != wasb.get(k)]
        self.expect(not other and nowb["state"] == "live", "factory B is as it was before, live (not the same: %s)"
                    % {k: (wasb.get(k), nowb.get(k)) for k in other})
        pv = m1.ok("POST", "/factories/%s/leave-alone/preview" % ida, {})
        r = self.kind_a(m1, "POST", "/factories/%s/leave-alone" % ida, {
            "request_id": self.tool.rid(), "preview_id": pv["preview_id"], "confirm": "leave_alone",
            "confirm_amount_sat_estimate": pv["amount_sat_estimate"], "passphrase": self.pw["m1"]})
        self.log("  leave-alone: preview %s, answer %s" % (json.dumps(pv), json.dumps(r)))

        def left():
            self.chain.mine(1)
            return re.search(r"exit_ended", m1.text())
        self.wait(left, "factory A's exit runs to its end")
        sent = set(re.findall(r"chain-broadcast-result txid=(\w+) outcome=accepted package=parent", m1.text()))
        self.expect(len(sent) == pv["blocks"] == 3 and not re.search(r"unexplained", m1.text()),
                    "its three signed transactions went out and were taken (%d)" % len(sent))
        nowb = self.factory_of(m1, txb)
        self.expect(nowb["state"] == "live" and nowb.get("exit_progress") is None, "factory B is not left: live")
        m1.stop()
        now = [e for e in self.dump(m1.data) if e[0] == "BTCH"]
        self.expect(len(now) > len(was) and now[:len(was)] == was, "every batch the folder held is there, byte for byte")
        self.expect(not any(t == REC_PROFILE for e in now[len(was):] for t, _ in e[3]), "no tree_profile was written beside it")

        self.step("factory B's record says a tree of newer software: the whole start is refused, and nothing written")
        was = self.folder(m1, profile(txb, 1, 3))
        files = sorted(os.listdir(m1.data))
        m1.start()
        s, _ = m1.call("POST", "/session", {"passphrase": self.pw["m1"]})
        m1.until(r"start-version-factory cause=builder-version-newer scope=%s version=3" % scb, 60)
        m1.until(r"this wallet holds a factory that needs newer software", 10)
        text = m1.text()
        self.expect("Install the newest version of Gazpacho" in text and "Do NOT restore this wallet from a backup" in text,
                    "the message says what to do, and what not to")
        self.expect("builder-version-mismatch" not in text and not re.search(r"broadcast-queued|node-log fund", text),
                    "nothing was run, sent or said for any factory")
        code = m1.proc.poll()
        if code is None:   # a program with penalties to watch stays up, and says so
            st = m1.ok("GET", "/status")
            self.log("  status: %s" % json.dumps(st)[:600])
            self.expect("version_mismatch" in json.dumps(st), "GET /status says node_stopped, version_mismatch")
            m1.proc.terminate()
        code = m1.proc.wait(timeout=30)
        self.expect(code == EXIT_VERSION, "the exit code is %d (%s)" % (EXIT_VERSION, code))
        self.expect([e for e in self.dump(m1.data) if e[0] == "BTCH"] == was and sorted(os.listdir(m1.data)) == files,
                    "no batch and no file was added or changed (sign-in answered %d)" % s)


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
