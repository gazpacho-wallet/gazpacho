#!/usr/bin/env python3
"""The signet payment run's driver (tools/signet_pay.py) over the real gazpacho-test, as far as a real program goes today.

    python3 -I signet_pay_real.py opening|payments GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR]

Test side only. signet_pay_test.py has the whole life over played programs; what those cannot show is here:

  opening   four wallets made over the local API, their words checked as a person does; the driver, killed twice inside the
            opening, brings them to the signed round on a regtest chain it does not mine, and the host's program refuses the
            funding by name (exit-plan-refused-tree): the driver stops there, the one coin unspent. When a build funds a
            solo factory this case fails at that name: it is then replaced by signet_pay_test.py's life over this program.
  payments  the driver's own payment steps over the stand-in factory of payments_harness.py: real programs, real journals,
            no chain. Programs killed at the driver's points, the driver's state taken up by another one; each payment once.
[MILESTONE-ONLY] MT-54: the second goes with the stand-in."""
import importlib.util
import os
import re
import shutil
import signal
import subprocess
import sys
import threading
import time
from types import SimpleNamespace

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "..", "tools")]
import pay_steps as P  # noqa: E402
import pay_wallet as PW  # noqa: E402
import payments_harness as H  # noqa: E402
import signet_pay as SP  # noqa: E402
import signet_pay_test as T  # noqa: E402
from gzp_harness import TEST_PASSPHRASE  # noqa: E402
from lobby import free_port  # noqa: E402

check = T.check


class Maker(PW.Api):
    """A new wallet over its program's own local API: created, its words read, checked, and forgotten here."""

    def __init__(self, exe, folder, who, chain_args, work):
        self.port, self.session = free_port(), None
        role = "host" if who == "host" else "member"
        net = ["--listen", "127.0.0.1:%d" % free_port()] if role == "host" else \
            ["--connect", "0279be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798@127.0.0.1:%d" % free_port()]
        env = {k: v for k, v in os.environ.items() if not k.startswith("GZP_TEST_")}
        self.p = subprocess.Popen([exe, "--data-dir", folder, "--role", role, "--name", who, "--interface-port", str(self.port), "--test-engines", "0", "--test-kdf-floor"] +
                                  net + chain_args, stdout=open(os.path.join(work, "make-%s.log" % who), "w"), stderr=subprocess.STDOUT,
                                  env=dict(env, XDG_RUNTIME_DIR=work))
        page, end = os.path.join(folder, "first-run.html"), time.time() + 60
        while time.time() < end and not os.path.exists(page):
            time.sleep(0.1)
        with open(page) as f:
            token = re.search(r"#start=([A-Za-z0-9_-]{43})", f.read()).group(1)
        self.session = self.ok("/session/start", {"start_token": token})["session"]
        self.ok("/wallet/create", {"confirm": "create_wallet", "passphrase": TEST_PASSPHRASE, "confirm_passphrase": TEST_PASSPHRASE})

    def ok(self, path, body):
        """One call; the interface's own pause between two that carry the passphrase is kept."""
        for _ in range(40):
            try:
                s, j = self.call("POST", path, body)
            except OSError:
                s, j = 503, {}
            if s in (200, 201, 202):
                return j
            if s not in (429, 503):
                break
            time.sleep(((j or {}).get("params") or {}).get("retry_after_s", 1) + 0.2)
        raise RuntimeError("POST %s: %s %s" % (path, s, str(j)[:300]))

    def words_checked(self):
        words = self.ok("/wallet/phrase/reveal", {"confirm": "show_words", "passphrase": TEST_PASSPHRASE})["words"]
        c = self.ok("/wallet/phrase/check-start", {})
        return self.ok("/wallet/phrase/check", {"check_id": c["check_id"], "passphrase": TEST_PASSPHRASE,
                                                "words": [words[i - 1] for i in c["positions"]]}).get("ok") is True

    def done(self):
        self.ok("/wallet/finish-setup", {"preset": "everyday", "find": "browse"})
        self.p.terminate()
        self.p.wait(timeout=60)


def opening(exe, work, bindir):
    st = T.Stage(work, bindir, "opening")
    try:
        st.program = exe
        shutil.rmtree(st.wallets)
        os.makedirs(st.wallets)
        chain = ["--test-regtest", "--chain-poll-ms", "250"] + st.shims[0].chain_args() + st.shims[1].chain_args()
        for who in SP.PARTIES:
            m = Maker(exe, os.path.join(st.wallets, who), who, chain, st.work)
            try:
                check(who == "m3" or m.words_checked(), "%s's wallet is made%s" % (who, ", its words not checked yet" if who == "m3" else " and its words checked"))
                m.done()
            finally:
                if m.p.poll() is None:
                    m.p.kill()
        rc, said = st.drive()
        check(rc == 1 and re.search(r"BACKUP-NOT-CONFIRMED: m3's", said) and st.funded() == 0, "a real wallet whose words were never checked is refused, before anything moves")
        shutil.rmtree(os.path.join(st.wallets, "m3"))
        m = Maker(exe, os.path.join(st.wallets, "m3"), "m3", chain, st.work)
        try:
            check(m.words_checked(), "m3's wallet is made and its words checked")
            m.done()
        finally:
            if m.p.poll() is None:
                m.p.kill()
        faults = [x for f in ("machine@opening:opened", "driver@opening:joined") for x in ("--test-fault", f)]
        for what in ("with its lobby open", "with every member joined"):
            rc, said = st.drive(*faults)
            check(rc == -9, "the run is stopped %s (%s)" % (what, rc if rc == -9 else said[-900:]))
        rc, said = st.drive(*faults)
        check(rc == 1 and "REFUSED-BY-THE-PROGRAM: exit-plan-refused-tree at host" in said, "started again it comes to the host's refusal of today, by name (%s)" % said[-900:])
        v = st.state()["values"]
        txid, vout = v["coin"].rsplit(":", 1)
        o = st.nodes[0].rpc("gettxout", txid, int(vout))
        check(o is not None and round(o["value"] * 1e8) == SP.S.COIN_SAT and st.funded() == 1, "the run's one coin, asked for once, is unspent")
        check("funding_txid" not in v and "24 words" in said, "no funding was taken for sent, and the driver says how the coin comes back")
        st.no_secret()
    finally:
        st.stop()


class StandIn(SP.Life):
    """The driver's Life over the stand-in factory: real programs, opened by --test-pay-live, without a chain."""
    real = False

    def __init__(self, run):
        super().__init__(run)
        self.logs, self.port = run.ctx.out, run.rec.get("port")
        for m in self.members.values():
            m.c = 7 + list(self.members).index(m.name)
        for p in self.parties():
            p.runs = run.rec.get("runs", {}).get(p.name, 0)

    def start(self, party, extra=()):
        p = H.Factory.start(self, party, PW.entropy(party.name) + tuple(extra))
        self.run.rec.state["values"].setdefault("runs", {})[party.name] = party.runs
        return p


class Bench(SP.Run):
    """The driver's Run with its factory already there, at a tip that stands still."""

    def tip(self):
        return 1000

    def depth(self, n):
        return None if n == "host" else 2

    def still_there(self):
        pass

    def start(self, who, *extra):
        f = self.life
        f.start(f.party(who))
        return who == "host" or f.party(who).proc.wait_for(r"chan-resumed channel=%s " % f.members[who].chan, timeout=60) is not None

    def load(self):
        if self.life is None:
            self.life = StandIn(self)
            self.life.hkey = self.rec.get("hkey")
        self.all_up()
        if self.book is None:
            self.book = self.life.book = SP.Book(SP.MEMBERS, 1000500, 0, 0, SP.Pinned(self.rec.state["values"].setdefault("keys_seen", {"host": self.life.hkey}), self.rec.save))
            for kind, *e in self.rec.get("book", []):
                getattr(self.book, kind)(*e)
            self.book.funding = {n: tuple(c["at"]) for n, c in self.rec["channels"].items()}


def payments(exe, work, _):
    spec = importlib.util.spec_from_file_location("signet_milestones", os.path.join(HERE, "..", "..", "tools", "signet-milestones.py"))
    drv = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(drv)
    SP.PAYMENTS = tuple((a, b, max(sat, 100)) for a, b, sat in SP.PAYMENTS)     # the stand-in's least payment
    out = os.path.join(work, "payments")
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(os.path.join(out, "PRIVATE"))
    os.makedirs(os.path.join(out, "wallets"))
    faults = ["m1@pay-05:sent", "host@pay-06:sent", "m3@pay-07:invoice", "m1@pay-10:sent", "host@pay-11:book-unsaved"]
    args = SimpleNamespace(wallets=os.path.join(out, "wallets"), fee_rate=0.1, cap_sat=10000, skip_payments=False, test_fault=faults)

    def taken_up():
        """Another driver on the same state."""
        rec = drv.Record(out)
        ctx = SimpleNamespace(rec=rec, out=out, private=os.path.join(out, "PRIVATE"), program=exe, args=args, chain=SimpleNamespace(pause_s=0.5))
        run = Bench(ctx, drv)
        SP.faults(ctx, drv, run)
        return run
    run = taken_up()
    f = run.life = StandIn(run)
    try:
        for p in f.parties():
            f.start(p)
        if not check(f.open_channels(), "the stand-in's three channels open"):
            return
        run.keep(hkey=f.hkey, port=f.port, E=100000)
        channels = {}
        for n, m in f.members.items():
            f.host.proc.wait_for("chan-own-raw channel=%s " % m.chan, timeout=60)      # said a moment after the channel is open
            tx = SP.L.CL.parse_tx(bytes.fromhex(P.Steps.raw(SimpleNamespace(hosts=[f.host.proc], members=f.members), n)))["inputs"][0]
            at = [tx["prev_txid"], tx["prev_vout"]]
            m.id = SP.OC.channel_id(*at)
            channels[n] = {"name": m.chan, "id": m.id, "at": at}
        run.keep(channels=channels)
        run.rec.finish("terms")
        for i in range(1, len(SP.PAYMENTS) + 1):
            run.at, run.again = "pay-%02d" % i, {}
            run.step(run.at)
            run.rec.finish(run.at)
            if i in (3, 8):
                for p in f.parties():
                    f.kill(p)
                run = taken_up()
                run.load()
                f = run.life
        book = run.book
        want = {"m1": 0, "m2": 0, "m3": 0}
        for a, b, sat in SP.PAYMENTS:
            want[b] += sat
            want[a] = want.get(a, 0) - sat
        check(book.bal == {n: want[n] for n in SP.MEMBERS}, "every payment moved once: %s" % book.bal)
        check(len(book.entries) == len(SP.PAYMENTS) and all(e[5] == "done" for e in book.entries), "none was made twice, none failed back")
        v = f.view()
        check(book.problems(v) == [], "both ends of every channel and every journal say the same")
        f.gone.add("m3")
        v = f.view()
        check(book.problems(v) == [], "with m3 gone, its channel is held to the ledger at the host's end (%s)" % book.problems(v)[:1])
        for d in (1, -1):
            v.journal["m3"] = (None, book.bal["m3"] + d)
            check(any("m3's channel" in x for x in book.problems(v)), "planted, %+d sat of m3's in the host's journal: refused" % d)
        f.gone.discard("m3")
        # run condition 8 over the real journals: a payment to a program that answers nothing is under way until it does
        check(run.under_way() == [], "nothing is under way after the last payment, by every journal")
        inv = f.invoice("m2", 100)
        m2 = f.members["m2"].proc.p
        os.kill(m2.pid, signal.SIGSTOP)
        code, *a = f.order("m3", inv, 100)
        _, r, why = f._call(f.members["m3"].proc, code, *a)
        check(r is not None and r[0] == 202 and run.under_way(), "a payment to m2, whose program stands still, is seen under way (%s, %s, %s)" % (r, why, run.under_way()))
        t = threading.Thread(target=run.stop, args=("m1", "the test"), daemon=True)
        t.start()
        time.sleep(5)
        check(t.is_alive() and f.up("m1"), "the driver does not stop m1 meanwhile")
        os.kill(m2.pid, signal.SIGCONT)
        t.join(60)
        check(not t.is_alive() and not f.up("m1") and run.under_way() == [], "m2 goes on, the payment ends, and only then m1 is stopped")
        check(not run.failed, "no check of the driver's failed (%s)" % run.failed[:2])
    except SP.Refused as e:
        check(False, "the payment steps end (%s)" % e)
    finally:
        for p in run.life.all_procs():
            if p.p.poll() is None:
                p.p.kill()


def main():
    case, exe, work = sys.argv[1], os.path.abspath(sys.argv[2]), os.path.abspath(sys.argv[3])
    bindir = sys.argv[4] if len(sys.argv) > 4 else os.environ.get("GZ_BITCOIN_BIN", "")
    if case == "opening" and not os.path.exists(os.path.join(bindir or "/nowhere", "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    {"opening": opening, "payments": payments}[case](exe, work, bindir)
    return check.result("signet_pay_real " + case, os.path.join(work, case))


if __name__ == "__main__":
    sys.exit(main())
