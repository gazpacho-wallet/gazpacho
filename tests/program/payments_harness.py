"""The payments harness (docs/SLICE-2-PLAN.md SL2-E5): a host and several
members, each its own gazpacho-test process, every channel taken as a
design-2 factory's past the gate (--test-pay-live, test builds only; the
setup of pay_live.py), payments driven member to member through the host.

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

Test side only, standard library only; nothing here is part of the program.

    Factory     the host and its members: start, stop (SIGTERM), kill
                (SIGKILL) and start again any of them; open one channel per
                member in one factory scope; pay(); a ledger of what every
                member must hold, to the satoshi.
    check_money after every step: each channel's balance on both of its
                ends equals the ledger, the members' balances add up to what
                they held at the start (nothing made or lost off chain), and
                each party's journal (read from a copy of its folder with
                gazpacho-test --test-dump-journal, which decodes the channel
                and payment records with the engines' own structures) says
                the same as the running program.

The chain: none by default (--no-chain, the tip given on standard input as
pay_live.py's runs). With a Regtest (CI only: a Bitcoin Core regtest node
and tools/esplora-regtest.py over it, regtest_kit's Node and Shim) every
process follows that chain (--test-regtest --chain-url), and blocks are mined
between payments, so expiries are taken against a tip that moves.
"""
import os
import re
import shutil
import signal
import struct
import subprocess
import time

import composite as C
from gzp_harness import Proc, cmd, copy_running, peer_id, unlock_args
from mine_blocks import mine_blocks

u64 = lambda v: struct.pack(">Q", v)  # noqa: E731
SCOPE = bytes([0x31]) * 32      # the factory every channel is in (pay_live.py's)
INDEX = struct.pack(">I", 3)
INVOICE_C = 94                  # PM-2's c at the stand-in depth: window + M_host + 2A (claim safety I-2)
CAP = 10000                     # sat: UNPROTECTED_MAX of the stand-in leaf's channel (1% of 1,000,500, at most
                                # 10,000; exit.md 4.6). No member is ever above it here (DESIGN-2-BUILD 2.4a).
PAY_OUT_STATE = {1: "pending", 2: "done", 3: "failed"}   # gz_pay_outp_t.state (gazpacho/payment.h)


class Regtest:
    """CI only: a regtest node of the test's own and the Esplora look-alike
    over it (regtest_kit), with a miner wallet."""

    def __init__(self, bindir, work):
        import regtest_kit
        self.node = regtest_kit.Node(bindir, work, "bitcoind", listen=False)
        try:
            self.shim = regtest_kit.Shim(self.node, log=os.path.join(work, "esplora.log"))
        except BaseException:
            self.node.stop()
            raise
        self.url = self.shim.url
        self.node.cli("createwallet", "miner")
        self.miner = self.node.cli("-rpcwallet=miner", "getnewaddress")
        self.mine(101)

    def mine(self, n):
        return mine_blocks(lambda m, k, to: self.node.cli(m, str(k), to), n, self.miner)

    def tip(self):
        return int(self.node.cli("getblockcount"))

    def stop(self):
        try:
            self.shim.stop()
        finally:
            self.node.stop()


class Party:
    """One process of the factory: its name, folder, role and the Proc running it."""

    def __init__(self, name, role, balance=0, c=0):
        self.name, self.role, self.opening, self.c = name, role, balance, c
        self.proc = None
        self.chan = None        # the channel's id as the program prints it (members)
        self.runs = 0


class Factory:
    def __init__(self, exe, work, check, members, regtest=None):
        """members: [(name, opening balance in sat)], each balance at most CAP."""
        self.exe, self.work, self.check, self.rt = exe, work, check, regtest
        shutil.rmtree(work, ignore_errors=True)
        self.logs = os.path.join(work, "logs")
        os.makedirs(self.logs)
        self.host = Party("host", "host")
        self.members = {}
        for i, (name, bal) in enumerate(members):
            assert 0 <= bal <= CAP, "the opening balance of %s is above the cap" % name
            self.members[name] = Party(name, "member", bal, 7 + i)
        self.ledger = {n: m.opening for n, m in self.members.items()}
        self.total = sum(self.ledger.values())
        self.hkey = self.port = None
        self.n_pay = 0
        self.fail_codes = {}    # payment hash prefix: the BOLT 4 code its payer's journal holds (0: none)

    # ---- processes -------------------------------------------------------

    def folder(self, party):
        return os.path.join(self.work, party.name)

    def chain_args(self):
        if self.rt:
            return ["--test-regtest", "--chain-url", self.rt.url, "--chain-poll-ms", "250"]
        return ["--no-chain"]

    def start(self, party, extra=()):
        party.runs += 1
        label = "%s-%d" % (party.name, party.runs)
        base = [self.exe, "--data-dir", self.folder(party), "--role", party.role, "--name", party.name,
                "--no-interface", "--test-commands", "--test-pay-live"] + self.chain_args()
        if party.role == "host":
            args = base + ["--listen", "127.0.0.1:%s" % (self.port or "0")]
        else:
            args = base + ["--reconnect-ms", "100", "--connect", "%s@127.0.0.1:%s" % (self.hkey, self.port)]
        party.proc = Proc(label, args + list(extra), self.logs, stdin=True)
        p = party.proc
        if party.role == "host":
            k = p.wait_for(r"host key=([0-9a-f]{66})")
            port = p.wait_for(r"listening address=127\.0\.0\.1:(\d+)")
            self.check(k is not None and port is not None, "%s listens" % label)
            if k and not self.hkey:
                self.hkey, self.port = k.group(1), port.group(1)
        else:
            self.check(p.wait_for(r"connected peer=%s" % peer_id(self.hkey), timeout=30) is not None,
                       "%s connects to the host" % label)
        return p

    def stop(self, party):
        """SIGTERM, and the exit status."""
        return party.proc.stop()

    def kill(self, party):
        """SIGKILL: no clean stop, as a power loss or a crash."""
        party.proc.p.send_signal(signal.SIGKILL)
        return party.proc.exit_code()

    def parties(self):
        return [self.host] + list(self.members.values())

    def all_procs(self):
        return [p.proc for p in self.parties() if p.proc]

    def stop_all(self):
        for p in self.all_procs():
            if p.p.poll() is None:
                p.p.kill()
        if self.rt:
            self.rt.stop()

    def wait_reconnected(self, marks, timeout=30):
        """Every member connected again to the host after the marks given."""
        ok = True
        for name, mark in marks.items():
            m = self.members[name]
            ok = m.proc.wait_for(r"connected peer=%s" % peer_id(self.hkey), start=mark, timeout=timeout) is not None and ok
        return ok

    def restart_host(self, kill=False):
        marks = {n: m.proc.mark() for n, m in self.members.items()}
        code = self.kill(self.host) if kill else self.stop(self.host)
        h = self.start(self.host)
        resumed = all(h.wait_for(r"node-log chan-resumed channel=%s " % m.chan, timeout=30) is not None
                      for m in self.members.values())
        self.check(resumed, "the host resumes every channel after its %s (exit %s)" % ("crash" if kill else "stop", code))
        self.check(self.wait_reconnected(marks), "every member reconnects to the restarted host")
        return code

    def restart_member(self, name, kill=False, extra=()):
        m = self.members[name]
        code = self.kill(m) if kill else self.stop(m)
        self.start(m, extra)
        self.check(m.proc.wait_for(r"node-log chan-resumed channel=%s " % m.chan, timeout=30) is not None,
                   "%s resumes its channel after its %s (exit %s)" % (name, "crash" if kill else "stop", code))
        return code

    # ---- channels --------------------------------------------------------

    def _call(self, p, code, *args):
        mark = p.mark()
        p.send(cmd(code, *args))
        r = C.wait_results(p, mark, 1)
        # a refusal (409) says its name, on a loaded machine late; any other answer has none to wait for
        why = p.wait_for(r"node-log pay-refused reason=(\w+)", start=mark, timeout=10 if r and r[0] == 409 else 1)
        return mark, (r[0] if r else None), (why.group(1) if why else None)

    def _keys(self, p, role, c):
        mark = p.mark()
        p.send(cmd(C.CH_KEYS, (12, SCOPE), (14, INDEX), (16, struct.pack(">I", c))))
        m = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark)
        return C.fields(m.group(1)) if m else None

    @staticmethod
    def _bp(k):
        return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

    def open_channels(self):
        """One channel per member, in one factory: each member's opening
        balance is CHP_CMD_OPEN's field 30 (test builds only)."""
        hc = self.host.proc
        for m in self.members.values():
            mp, cc = m.proc, struct.pack(">I", m.c)
            hk, mk = self._keys(hc, "host", m.c), self._keys(mp, "member", m.c)
            mkey = mp.wait_for(r"member key=([0-9a-f]{66})").group(1)
            _, r, _ = self._call(mp, C.SET_CONDITIONS,
                                 (12, struct.pack(">BHQIIIHBB", 0, 0, 0, C.FEE_CAP, 0, 0, 0, 0, 0)),
                                 (14, struct.pack(">I", 0)))
            self.check(r is not None and r[0] == 200, "%s saves conditions with a fee cap" % m.name)
            extra = [(30, u64(m.opening))] if m.opening else []
            mm, hm = mp.mark(), hc.mark()
            mp.send(cmd(C.CH_OPEN, (12, bytes.fromhex(self.hkey)), (14, SCOPE), (16, INDEX), (18, cc),
                        (20, bytes.fromhex(hk["factory"])), (22, self._bp(hk)), *extra))
            mo = mp.wait_for(r"node-log chan-opened channel=(\w+) role=member", start=mm)
            hc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(mkey)), (14, SCOPE), (16, INDEX), (18, cc),
                        (20, bytes.fromhex(mk["factory"])), (22, self._bp(mk)), (24, bytes.fromhex(mk["K"])),
                        (26, bytes.fromhex(mk["payout"])), *extra))
            if not self.check(mo is not None, "%s's channel opens" % m.name):
                return False
            m.chan = mo.group(1)
            ok = hc.wait_for(r"node-log chan-own channel=%s n=0" % m.chan, start=hm, timeout=20) is not None and \
                mp.wait_for(r"node-log chan-signed-other channel=%s n=0" % m.chan, start=mm, timeout=20) is not None
            if not self.check(ok, "%s's channel: commitment 0 on both sides" % m.name):
                return False
        return True

    def status(self, p, chan):
        mark = p.mark()
        p.send(cmd(C.CH_STATUS, (12, bytes.fromhex(chan))))
        m = p.wait_for(r"node-log (chan-status .*)", start=mark)
        r = C.wait_results(p, mark, 1)   # its own result, so the next call's mark is after it
        return C.fields(m.group(1)) if m and r and r[0][0] == 200 else {}

    def balances(self):
        """{member: (its own view, the host's view)} of its channel's member balance."""
        out = {}
        for n, m in self.members.items():
            out[n] = (int(self.status(m.proc, m.chan).get("member_balance", -1)),
                      int(self.status(self.host.proc, m.chan).get("member_balance", -1)))
        return out

    def wanted(self):
        return {n: (v, v) for n, v in self.ledger.items()}

    def settle(self, timeout=30):
        """Wait until every channel's two ends show the ledger; the last view."""
        end, got = time.time() + timeout, None
        while time.time() < end:
            got = self.balances()
            if got == self.wanted():
                break
            time.sleep(0.3)
        return got

    # ---- the journal -----------------------------------------------------

    def dump(self, party):
        """The --test-dump-journal lines of the party's journal, read from a
        copy of its folder (the program may be running: a torn tail is read
        up to the tear). None if the dump fails."""
        copy = os.path.join(self.work, "jcopy", party.name)
        shutil.rmtree(copy, ignore_errors=True)
        copy_running(self.folder(party), copy, leave_out=("*.sock", "lock"))
        with open(os.path.join(copy, "identity")) as f:
            role, network = f.read().split()
        net = ["--test-regtest"] if network == "regtest" else ["--network", network]
        r = subprocess.run(unlock_args([self.exe, "--data-dir", copy, "--role", role] + net +
                                       ["--no-chain", "--test-dump-journal"]),
                           capture_output=True, text=True, timeout=120)
        return r.stdout.splitlines() if r.returncode == 0 else None

    def journal_money(self, party, lines=None):
        """What the party's journal says now: ({channel id prefix: the
        member_balance of its latest record}, {payment hash prefix: its state
        in the latest payment record}). lines: a dump() the caller holds."""
        lines = self.dump(party) if lines is None else lines
        chans, pays = {}, {}
        if lines is None:
            return None, None
        for line in lines:
            if line.startswith("journal-chan "):
                kv = dict(w.split("=", 1) for w in line.split()[1:])
                chans[kv["channel"]] = int(kv["member_balance"])
            elif line.startswith("journal-pay "):
                pays = {}   # each payment record holds the engine's whole state: the latest one counts
            elif line.startswith("journal-pay-out "):
                kv = dict(w.split("=", 1) for w in line.split()[1:])
                pays[kv["hash"]] = PAY_OUT_STATE.get(int(kv["state"]), kv["state"])
                self.fail_codes[kv["hash"]] = int(kv["fail_code"])
        return chans, pays

    def pay_state(self, payer, inv, want, timeout=30):
        """The payment's state in the payer's journal, once it is `want` or the time is up."""
        end, state = time.time() + timeout, None
        while time.time() < end:
            _, pays = self.journal_money(self.members[payer])
            state = (pays or {}).get(inv[:8].hex())
            if state == want:
                break
            time.sleep(0.3)
        return state

    def journal_balances(self):
        """{member: (its journal's balance, the host's journal's balance)} of its channel."""
        hc, _ = self.journal_money(self.host)
        out = {}
        for n, m in self.members.items():
            mc, _ = self.journal_money(m)
            out[n] = ((mc or {}).get(m.chan[:16], -1), (hc or {}).get(m.chan[:16], -1))
        return out

    def check_money(self, step):
        """After a step: both ends of every channel equal the ledger; the
        members' balances add up to the start's; every journal says the same."""
        live = self.settle()
        jb = self.journal_balances()
        for problem in disagreements(self.ledger, self.total, live, jb):
            self.check(False, "%s: %s" % (step, problem))
        self.check(True, "%s: every channel's two ends and every journal hold the ledger to the satoshi %s"
                   % (step, self.ledger))
        return live

    # ---- payments --------------------------------------------------------

    def invoice(self, payee, amount):
        p = self.members[payee].proc
        im, r, why = self._call(p, C.PAY_INVOICE, (12, u64(amount)), (14, u64(3600)))
        if not self.check(r is not None and r[0] == 201, "%s issues an invoice of %d sat (%s, %s)" % (payee, amount, r, why)):
            return None
        dec = p.wait_for(r"node-log pay-test-invoice decoded=([0-9a-f]{342})", start=im, timeout=5)
        return bytes.fromhex(dec.group(1)) if dec else None

    def send(self, payer, inv, amount):
        _, r, why = self._call(self.members[payer].proc, C.PAY_SEND, (12, inv), (14, u64(10000)), (16, u64(amount)),
                               (18, u64(amount + 10)))
        return r, why

    def pay(self, payer, payee, amount, fails=False, fail_code=None, mine=True):
        """One payment through the host. fails: the payment is expected to
        be failed back (nothing moves), with the BOLT 4 code fail_code if
        given. mine: in the regtest form, a block first (False for a payment
        at an exact edge: each process follows the chain on its own poll, so
        a fresh block can reach the host before the payer, and the payer's
        expiry is then one block short at the host; review B of #361 L-2).
        The ledger follows; the money and the journals are checked; the
        payer's journal holds the payment's end."""
        self.n_pay += 1
        step = "payment %d (%s -> %s, %d sat%s)" % (self.n_pay, payer, payee, amount, ", fails" if fails else "")
        if self.rt and mine:
            self.rt.mine(1)   # a new tip before each payment (CI only)
            # Every party takes the expiries against that tip: the payer's h_out = tip + c + PAD, the
            # host's and the payee's checks of it (PM-6). Sent while one of them is a block behind, the
            # boundary payments (the final expiry one block short of L8, then exactly at L8) went either
            # way by which chain poll ran first.
            h = int(self.rt.node.cli("getblockcount"))
            seen = [p.proc.wait_for(r"chain-tip(?:-synced| told)? height=%d\b" % h, timeout=30) is not None
                    for p in (self.members[payer], self.members[payee], self.host)]
            self.check(all(seen), "%s: payer, payee and host at the new tip %d before it is sent (%s)" % (step, h, seen))
        inv = self.invoice(payee, amount)
        if not self.check(inv is not None, "%s: the invoice's decoded form" % step):
            return False
        self.check(struct.unpack(">Q", inv[65:73])[0] == amount * 1000, "%s: the invoice is for %d msat" % (step, amount * 1000))
        # claim safety I-2 (payment.md PM-2, fix round 1): c = (n + 1)*A + (B - 1) + M_host + A + FINAL_SLACK at
        # the stand-in depth 8 (n = 11): 74 + 8 + 6 + 6 = 94; the member's M_spike is not in it (at signet's M
        # = M_host + A the same 94 as before I-2)
        self.check(struct.unpack(">I", inv[73:77])[0] == INVOICE_C, "%s: the invoice's final delta c is %d (%d)" %
                   (step, INVOICE_C, struct.unpack(">I", inv[73:77])[0]))
        hm = self.host.proc.mark()
        r, why = self.send(payer, inv, amount)
        self.check(r is not None and r[0] == 202, "%s: the payer sends it (%s, %s)" % (step, r, why))
        want = "failed" if fails else "done"
        state = self.pay_state(payer, inv, want)
        self.check(state == want, "%s: the payer's journal holds the payment as %s (%s)" % (step, want, state))
        if fails and fail_code is not None:
            got = self.fail_codes.get(inv[:8].hex())
            self.check(got == fail_code, "%s: failed back with code 0x%04x (%s)" % (step, fail_code,
                                                                                    None if got is None else "0x%04x" % got))
        if not fails:
            self.ledger[payer] -= amount
            self.ledger[payee] += amount
        self.check_money(step)
        if not fails:
            self.check(self.host.proc.find(r"pay-not-taken|chan-drop|pay-not-set-up|pay-role-mismatch", start=hm)[0] is None,
                       "%s: the host took every message" % step)
        return True

    def no_errors(self, step):
        for p in self.parties():
            self.check(p.proc.count(r"node-error") == 0, "%s: %s printed no node-error line" % (step, p.proc.name))


def disagreements(ledger, total, live, journal):
    """What does not agree, as sentences (none: all agree). ledger: {member:
    sat}; live and journal: {member: (the member's view, the host's view)};
    total: what the members held in all at the start."""
    out = []
    for n, v in sorted(ledger.items()):
        if (live or {}).get(n) != (v, v):
            out.append("%s's channel: running ends %s, ledger %d" % (n, (live or {}).get(n), v))
        if (journal or {}).get(n) != (v, v):
            out.append("%s's channel: journals (member's, host's) %s, ledger %d" % (n, (journal or {}).get(n), v))
        if not 0 <= v <= CAP:
            out.append("%s holds %d, above the cap %d" % (n, v, CAP))
    if sum(ledger.values()) != total:
        out.append("the members hold %d in all, %d at the start" % (sum(ledger.values()), total))
    return out


def channel_kind(name):
    """A channel message's kind (messages.md 14; core/node/chanpart.c kind_of)."""
    return {"add": 1034, "fulfill": 1036, "fail": 1038, "commit": 1044, "revoke": 1046}[name]


def chan_records(lines, channel=None):
    """[(incarnation, flags, own_n, member_balance)] of every channel record
    (of `channel`, an id prefix, if given) in a --test-dump-journal output,
    in journal order; flags are the engine's GZ_CHE_REC_* of the record's
    batch."""
    out, inc = [], None
    for line in lines:
        m = re.match(r"journal-batch inc=(\d+) ", line)
        if m:
            inc = int(m.group(1))
        m = re.match(r"journal-chan .*channel=([0-9a-f]+) flags=0x([0-9a-f]+) own_n=(\d+) member_balance=(\d+) ",
                     line)
        if m and (channel is None or channel.startswith(m.group(1))):
            out.append((inc, int(m.group(2), 16), int(m.group(3)), int(m.group(4))))
    return out


def pay_record_types(lines):
    """The types of every payment record in a --test-dump-journal output."""
    return [int(m.group(1), 16) for m in (re.match(r"journal-pay type=0x([0-9a-f]{8})", l) for l in lines) if m]
