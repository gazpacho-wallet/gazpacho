#!/usr/bin/env python3
"""program_slice2 (docs/SLICE-2-PLAN.md, SL2-E5): the Slice 2 payments harness.

    python3 -I slice2.py PATH_TO_GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR]

Every party is a separate gazpacho-test process (a host and members); with
a bitcoind (BITCOIN_BIN_DIR or GZ_BITCOIN_BIN) they run on our own regtest
node behind the Esplora look-alike (slice1.Regtest), otherwise without a
chain (the self-tests need none; the scenarios are skipped then).

What the harness gives a scenario (class World):
  - start(who, step=None, *extra) / stop(who) / kill(who) / restart(who):
    any program, by name, on its own folder. stop is SIGTERM, kill SIGKILL.
  - a named kill point (step=), the plan's 4.2 points:
        "after-record:T"   --test-crash-after-record T (hex): exit once a batch
                           with a record of type T is durable, before its sends;
        "after-send:K:M"   --test-kill-after-send K:M (SL2-E4): exit once the
                           M-th message of kind K has been sent, before any
                           later write;
        "at-write:K"       --test-kill-at K: SIGKILL before the K-th storage
                           write, sync or rename;
        "on-line:REGEX"    the harness itself sends SIGKILL when the program
                           writes a line matching REGEX.
    killed(who) waits for the program to end that way and tells how.
  - ledger(snapshot): the off-chain ledger (tools/channel-ledger.py): every
    channel's outputs sum to its funding output, two views of a commitment
    agree, a party's balance is what its views give it, and every payment's
    three balance changes agree. chain_ledger(...) runs P1's on-chain
    tools/chain-ledger.py over the look-alike, for what reaches the chain.

Self-tests (run now, and on every run):
  H1  start: a host and two members; both members connect and every test
      ping is answered.
  H2  kill at a named step, after a send: the host, killed after its third
      answer (after-send:32767:3), exits with the test code; the members
      hold exactly three answers between them and the host's journal exactly
      three ping records.
  H3  restart: the host, restarted on its folder at the same address, is in
      a new incarnation; both members reconnect and every ping is answered;
      its journal holds each member's pings, no one lost.
  H4  kill at a named step, after a record (after-record:7e570001): the
      host exits with the test code once a ping record is durable; restarted,
      every ping is answered.
  H5  kill by the harness at a line (on-line:): member m2 is SIGKILLed at its
      first answer, restarted, and gets the rest.
  H6  stop and restart: a member stopped with SIGTERM exits 0 and comes back.
  H7  the off-chain ledger on a hand-built state (R2-1's end): it balances;
      one satoshi altered in an output, a balance or a payment's change
      fails it, naming the check.
  H8  the payment engine probe: a host given --test-host-no-remove says
      whether the switch acts; the scenarios below run only if it does.

Scenarios (section 4 of the plan): R2-1 to R2-16, the kill matrix (4.2) and
what reaches the chain (4.3). Each is SKIPPED with its reason while the
channel and payment engines do not exist (H8 reads "acts=no"), or without
bitcoind. Once the engine acts, a scenario whose body is not written yet
FAILS (never passes unwritten). Exit: 0 when every self-test passes (the
skipped scenarios are listed), 1 otherwise.
"""
import importlib.util
import os
import re
import shutil
import signal
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, Proc, dump_journal, free_port, kill_all, ping_payloads  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, "..", "..", "tools")
EXIT_TEST = 70          # GZP_EXIT_TEST: a --test-crash-* or --test-kill-after-send hook fired
PING_KIND = 32767       # the test engines' kind: a host's answers to test pings
PING_RECORD = "7e570001"
PINGS = 4               # test pings per member

check = Checks()


def load_tool(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


channel_ledger = load_tool("channel_ledger", os.path.join(TOOLS, "channel-ledger.py"))


# ---- named kill points ----------------------------------------------------

def step_args(step):
    """(program options, line regex for the harness's own SIGKILL or None) of a named step."""
    if step is None:
        return [], None
    kind, _, rest = step.partition(":")
    if kind == "after-record" and re.fullmatch(r"[0-9a-f]{1,8}", rest):
        return ["--test-crash-after-record", rest], None
    if kind == "after-send" and re.fullmatch(r"\d+:\d+", rest):
        return ["--test-kill-after-send", rest], None
    if kind == "at-write" and re.fullmatch(r"\d+", rest):
        return ["--test-kill-at", rest], None
    if kind == "on-line" and rest:
        return [], rest
    raise ValueError("unknown kill point %r" % step)


class Party:
    def __init__(self, who, role):
        self.who, self.role, self.runs, self.proc, self.step, self.extra = who, role, 0, None, None, []


class World:
    """A host and members, each its own process on its own folder."""

    def __init__(self, exe, work, name, rt=None):
        self.exe, self.rt = exe, rt
        self.work = os.path.join(work, name)
        self.logs = os.path.join(self.work, "logs")
        shutil.rmtree(self.work, ignore_errors=True)
        os.makedirs(self.logs)
        self.port, self.hkey, self.parties, self.procs = free_port(), None, {}, []

    def folder(self, who):
        return os.path.join(self.work, who)

    def args(self, p):
        a = [self.exe, "--data-dir", self.folder(p.who), "--role", p.role, "--name", p.who, "--no-interface"]
        if self.rt:
            a += ["--test-regtest", "--chain-url", self.rt.url, "--chain-poll-ms", "250"]
        else:
            a += ["--no-chain"]
        if p.role == "host":
            a += ["--listen", "127.0.0.1:%d" % self.port, "--max-per-address", "0"]
        else:
            a += ["--reconnect-ms", "100", "--connect", "%s@127.0.0.1:%d" % (self.hkey, self.port)]
        return a

    def start(self, who, step=None, *extra, role=None):
        """Start `who` (a host if it is the first party or role="host"), at kill point `step`."""
        p = self.parties.get(who)
        if p is None:
            p = self.parties[who] = Party(who, role or ("host" if not self.parties else "member"))
        if p.role == "member" and not self.hkey:
            raise RuntimeError("start the host first")
        opts, line = step_args(step)
        p.runs += 1
        p.step, p.extra = step, list(extra)
        p.proc = Proc("%s-%d" % (who, p.runs), self.args(p) + opts + list(extra), self.logs)
        self.procs.append(p.proc)
        if p.role == "host":
            k = p.proc.wait_for(r"host key=([0-9a-f]{66})")
            if k:
                self.hkey = k.group(1)
        if line:
            threading.Thread(target=self._kill_at_line, args=(p.proc, line), daemon=True).start()
        return p.proc

    @staticmethod
    def _kill_at_line(proc, line):
        if proc.wait_for(line, timeout=600) is not None and proc.p.poll() is None:
            proc.p.send_signal(signal.SIGKILL)

    def proc(self, who):
        return self.parties[who].proc

    def stop(self, who):
        return self.proc(who).stop()

    def kill(self, who):
        p = self.proc(who)
        if p.p.poll() is None:
            p.p.send_signal(signal.SIGKILL)
        return p.exit_code()

    def killed(self, who, timeout=60):
        """How `who` ended at its kill point: "test-exit" (the program's own
        hook, exit 70), "sigkill", None if still running, or "exit N"."""
        code = self.proc(who).exit_code(timeout) if self.proc(who).p.poll() is None else self.proc(who).exit_code()
        if code == EXIT_TEST:
            return "test-exit"
        if code == -signal.SIGKILL:
            return "sigkill"
        return None if code is None else "exit %d" % code

    def restart(self, who, step=None, *extra):
        """`who` again on its folder with its options, without its old kill
        point unless given; `extra`, if any, replaces its options."""
        p = self.parties[who]
        if p.proc and p.proc.p.poll() is None:
            raise RuntimeError("%s is still running" % who)
        return self.start(who, step, *(extra or p.extra))

    def journal(self, who):
        return dump_journal(self.folder(who), self.exe)

    def close(self):
        kill_all(self.procs)


def ledger(snapshot):
    """The off-chain ledger's failures for a snapshot ([] if it balances)."""
    return channel_ledger.check(snapshot)


def chain_ledger(rt, funding_sat, txids, *opts):
    """P1's on-chain ledger over the look-alike: (exit code, output)."""
    args = [sys.executable, "-I", os.path.join(TOOLS, "chain-ledger.py"), "--server", rt.url, "--one-server",
            "--funding", str(funding_sat)] + list(opts) + list(txids)
    r = subprocess.run(args, capture_output=True, text=True, timeout=300)
    return r.returncode, r.stdout + r.stderr


# ---- self-tests -------------------------------------------------------------

def pings_world(exe, work, name, rt):
    """A host and two members that send test pings (the test engines)."""
    w = World(exe, work, name, rt)
    w.start("host", None, "--test-engines", "1")
    return w


def member(w, who, step=None):
    return w.start(who, step, "--test-pings", str(PINGS), "--test-ping-ms", "100")


def h1_to_h3(exe, work, rt):
    w = pings_world(exe, work, "h1", rt)
    try:
        h = w.proc("host")
        check(w.hkey is not None and h.wait_for(r"ready incarnation=1") is not None, "H1: the host starts")
        m1, m2 = member(w, "m1"), member(w, "m2")
        check(m1.wait_for(r"pings-done", timeout=60) is not None and m2.wait_for(r"pings-done", timeout=60) is not None,
              "H1: two members connect and every ping is answered")
        check(h.count(r"(?<!dis)connected peer=") >= 2, "H1: the host saw both members")
        w.stop("m1")
        w.stop("m2")
        w.stop("host")
        before = len(ping_payloads(w.journal("host")))
        check(before == 2 * PINGS, "H1: the host's journal holds every ping (%d)" % before)

        # H2: a fresh world, the host killed after its third answer.
        w.close()
        w = World(exe, work, "h2", rt)
        w.start("host", "after-send:%d:3" % PING_KIND, "--test-engines", "1")
        m1, m2 = member(w, "m1"), member(w, "m2")
        how = w.killed("host")
        check(how == "test-exit", "H2: the host ends at its kill point after-send:%d:3 (%s)" % (PING_KIND, how))
        time.sleep(1)
        answers = m1.count(r"pong peer=") + m2.count(r"pong peer=")
        saved = ping_payloads(w.journal("host"))
        check(answers == 3 and len(saved) == 3,
              "H2: three answers at the members (%d), three ping records in the journal (%d)" % (answers, len(saved)))

        # H3: restarted on its folder and address, without the kill point.
        h2 = w.restart("host")
        check(h2.wait_for(r"ready incarnation=2") is not None, "H3: the host restarts in a new incarnation")
        check(m1.wait_for(r"pings-done", timeout=60) is not None and m2.wait_for(r"pings-done", timeout=60) is not None,
              "H3: both members reconnect and every ping is answered")
        w.stop("m1")
        w.stop("m2")
        w.stop("host")
        saved = ping_payloads(w.journal("host"))
        want = {"%s/%d" % (who, k) for who in ("m1", "m2") for k in range(PINGS)}
        got = {x.decode(errors="replace") for x in saved}
        check(want <= got, "H3: the journal holds each member's every ping (missing %s)" % sorted(want - got))
    finally:
        w.close()


def h4_h5_h6(exe, work, rt):
    w = World(exe, work, "h4", rt)
    try:
        w.start("host", "after-record:%s" % PING_RECORD, "--test-engines", "1")
        m1 = member(w, "m1")
        how = w.killed("host")
        h = w.proc("host")
        check(how == "test-exit" and h.find(r"test-crash after-record type=%s" % PING_RECORD)[0] is not None,
              "H4: the host ends once a ping record is durable (%s)" % how)
        check(m1.count(r"pong peer=") == 0, "H4: before its answer left (the member has none)")
        w.restart("host")
        check(m1.wait_for(r"pings-done", timeout=60) is not None, "H4: restarted, the host answers every ping")

        # H5: the harness kills m2 at its first answer.
        member(w, "m2", step="on-line:pong peer=")
        how = w.killed("m2")
        check(how == "sigkill", "H5: m2 is SIGKILLed by the harness at its line (%s)" % how)
        m2b = w.restart("m2")
        check(m2b.wait_for(r"pings-done", timeout=60) is not None, "H5: m2 restarted gets every answer")

        # H6: a stop and a restart.
        code = w.stop("m1")
        check(code == 0, "H6: m1 stopped with SIGTERM exits 0 (%s)" % code)
        m1b = w.restart("m1")
        check(m1b.wait_for(r"ready incarnation=", timeout=30) is not None and
              m1b.wait_for(r"connected peer=", timeout=30) is not None, "H6: m1 comes back and reconnects")
    finally:
        w.close()


def hand_built():
    """R2-1's end by hand: two 100,000-sat channels, fee 300, two anchors each."""
    def views(member, host_sat, member_sat):
        outs = [{"to": "host", "sat": host_sat}, {"to": member, "sat": member_sat},
                {"to": "anchor", "sat": 240}, {"to": "anchor", "sat": 240}]
        return [{"party": p, "commitment": 4, "fee_sat": 300, "outputs": [dict(o) for o in outs]}
                for p in ("host", member)]
    return {
        "channels": [{"id": "host-m1", "funding_sat": 100000, "views": views("m1", 61221, 37999)},
                     {"id": "host-m2", "funding_sat": 100000, "views": views("m2", 87221, 11999)}],
        "balances": {"host": 148442, "m1": 37999, "m2": 11999},
        "payments": [
            {"id": "p1", "state": "done", "amount_sat": 5000, "fee_sat": 1, "payer": "m1", "host": "host", "payee": "m2",
             "before": {"m1": 40000, "host": 148440, "m2": 10000}, "after": {"m1": 34999, "host": 148441, "m2": 15000}},
            {"id": "p2", "state": "done", "amount_sat": 3000, "fee_sat": 1, "payer": "m2", "host": "host", "payee": "m1",
             "before": {"m2": 15000, "host": 148441, "m1": 34999}, "after": {"m2": 11999, "host": 148442, "m1": 37999}}]}


def h7():
    import copy
    s = hand_built()
    check(ledger(s) == [], "H7: the hand-built state balances %s" % ledger(s))
    for what, fn, want in (
            ("an output one satoshi short", lambda s: s["channels"][0]["views"][0]["outputs"][1].update(sat=37998), "C1"),
            ("one view one satoshi apart", lambda s: (s["channels"][1]["views"][1]["outputs"][0].update(sat=87220),
                                                     s["channels"][1]["views"][1]["outputs"][1].update(sat=12000)), "C2"),
            ("a balance one satoshi off", lambda s: s["balances"].update(m2=12000), "C3"),
            ("a payment's change one satoshi off", lambda s: s["payments"][1]["after"].update(host=148443), "P1")):
        t = copy.deepcopy(s)
        fn(t)
        f = ledger(t)
        check(any(x.startswith(want) for x in f), "H7: %s fails %s %s" % (what, want, f))


def h8(exe, work, rt):
    """1 if the payment engine reads the switches, 0 if not, None if the probe failed."""
    w = World(exe, work, "h8", rt)
    try:
        h = w.start("host", None, "--test-host-no-remove")
        m = h.wait_for(r"test-switch name=--test-host-no-remove value=1 acts=(yes|no)", timeout=30)
        check(m is not None, "H8: the host says whether --test-host-no-remove acts")
        return None if m is None else int(m.group(1) == "yes")
    finally:
        w.close()


# ---- the scenarios (docs/SLICE-2-PLAN.md section 4) ----------------------

ENGINES = "the channel and payment engines (SL2-B4a2, SL2-A5, wired by SL2-E1a)"
SCENARIOS = (
    ("R2-1", "m1 pays m2 5,000 through the host, then m2 pays m1 3,000", None),
    ("R2-2", "20 payments both ways, 12 in flight; the 13th refused", None),
    ("R2-3", "final expiry one block short of L8 (--test-final-cltv-short 1) fails back", None),
    ("R2-4", "the host accepts M_host + 1 short of its delta (--test-host-accept-short-delta), loses its own money", None),
    ("R2-5", "a payment after host_stop_credit(m2) is refused at once", None),
    ("R2-6", "above UNPROTECTED_MAX with the folder copy failing or incomplete: no release", None),
    ("R2-7", "a payment toward an INTERIM factory's member is refused (L1)", None),
    ("R2-8", "the host stopped with a payment pending: nothing lost", None),
    ("R2-13", "the host restored from an old backup publishes nothing until its guard is current", None),
    ("R2-14", "a member with no watcher and no tower refuses incoming payments", None),
    ("R2-15", "a join one satoshi over max_exit_cost is refused, at the limit it joins", None),
    ("R2-16", "the host publishes a revoked commitment after E; the locked watcher's penalty confirms", None),
    ("4.2-payer", "the payer killed at every record and send point (after-record, after-send)", None),
    ("4.2-host", "the host killed at every record and send point, and after the payee's fulfil", None),
    ("4.2-payee", "the payee killed at every record and send point", None),
    ("4.2-payee-late", "the payee killed with a released secret, restarted after go_on_chain_by(h)", None),
    ("R2-9", "the host publishes a revoked commitment with two payments (--test-host-publish-revoked)", None),
    ("R2-10", "m2 released a secret, the host never removes it (--test-host-no-remove): m2 goes on chain", None),
    ("R2-10c", "as R2-10 with no wallet coin: the cap, anchor-only children at 0.1 sat/vB", None),
)


def scenarios(engine, rt):
    """Run, skip or fail each scenario; returns the skipped ones' lines."""
    skipped = []
    for sid, title, body in SCENARIOS:
        if not engine:
            why = "needs %s; the program says its payment switches do not act yet (H8: acts=no)" % ENGINES
        elif rt is None:
            why = "needs bitcoind (BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)"
        else:
            why = None
        if why:
            skipped.append("SKIP %s (%s): %s" % (sid, title, why))
            continue
        if body is None:
            check(False, "%s (%s): the payment engine acts, but this scenario is not written yet" % (sid, title))
            continue
        body(rt)
    return skipped


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    bindir = sys.argv[3] if len(sys.argv) > 3 and sys.argv[3] else os.environ.get("GZ_BITCOIN_BIN", "")
    os.makedirs(work, exist_ok=True)
    rt = None
    if bindir and os.path.exists(os.path.join(bindir, "bitcoind")):
        import slice1
        rt = slice1.Regtest(bindir, work)
        print("on regtest: our own bitcoind behind the Esplora look-alike")
    else:
        print("no bitcoind: the self-tests run without a chain; every scenario is skipped")
    try:
        h1_to_h3(exe, work, rt)
        h4_h5_h6(exe, work, rt)
        h7()
        engine = h8(exe, work, rt)
        for line in scenarios(engine, rt):
            print(line)
    finally:
        if rt:
            rt.stop()
    return check.result("program_slice2", work)


if __name__ == "__main__":
    sys.exit(main())
