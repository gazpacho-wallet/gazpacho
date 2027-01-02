"""The payment run of tools/signet-milestones.py (--milestone pay): the whole life of a solo factory with payments in it,
on a chain whose blocks nobody here makes. docs/runbooks/signet-payment-run.md is its runbook.

A module of that driver, not a second one: its record (state.json, WALKTHROUGH.md), its chain sources, its coin from the
paying wallet, its programs and its ledger are the driver's; the payments, the expected ledger, the dates and the
comparison are those of the same run on regtest (tests/program/solo_payments_regtest.py and what it stands on).

The run is a list of named steps (Run.steps). Each is saved as it ends, and inside a step everything that could be done
twice is saved BEFORE it is done: the request for the coin, the lobby's terms, each payment's invoice. So a stop of the
driver, of a program or of the machine, at any moment, resumes at the same step with the same command:
  - the coin is asked for once (fund_host in the driver);
  - a lobby is opened again only while the run's one coin is unspent on every server, so the factory is funded from that
    coin or not at all, and never from two;
  - a payment is known by its invoice: the payer's journal says whether that invoice was sent, and only one that never was
    is sent, or sent again. The program pays one invoice once;
  - the driver itself broadcasts nothing. A transaction the servers forgot is sent again by the program that made it.

Blocks are waited for by height, never by a clock. No key, seed or phrase is read, asked for or written: the wallets are
made and their words checked beforehand by a person, and each party's keys are pinned as both ends first showed them.
Every refusal has a name (Refused). Built on tentative owner decisions (2026-12-07)."""
import contextlib
import copy
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time
from types import SimpleNamespace

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tests", "program"))
import d2_ready_regtest as D2  # noqa: E402
import gzp_harness  # noqa: E402
import hostpay as HP  # noqa: E402
import lobby  # noqa: E402
import own_commit as OC  # noqa: E402
import pay_ledger as L  # noqa: E402
import pay_steps as P  # noqa: E402
import payments_harness as H  # noqa: E402
import run_dates as RD  # noqa: E402
import slice1  # noqa: E402
import solo_factory_regtest as S  # noqa: E402

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
MEMBERS = S.MEMBERS
PARTIES = ("host",) + MEMBERS
CAP_MAX = 10000                       # UNPROTECTED_MAX (exit.md 4.6): 1 % of a channel of 1,000,000, and the most there is
COIN_LEAST = 8003157                  # what the lobby's opening asks of the host at these terms (solo_factory_regtest.COIN_SAT)
LIFE_LEAST, LIFE_MOST = 144, 1008     # lifetime and wind-down together: the claim delay's floor; a week of blocks
TREE_VB, DISTRIBUTION_VB = 167, 210   # one key spend, two or three P2TR outputs and an anchor
FUNDING, ACTIVE, CANCELLED, FAILED = 4, 5, 6, 7        # a lobby's state (gazpacho/lobby.h)
REC_WORDS_CHECKED = 0x000d0004        # journal.md 9.1: the person's 24 words were checked
BURIAL = 3
RESTARTS = 5                          # how often one program is started again within a step
TRIES = 3                             # how many invoices one payment may take: each only after the last one FAILED for good
LOBBY_S = 6 * 3600                    # a lobby's deadline: signet's servers may keep the programs waiting
SAY_S = 1800                          # how often a wait says what it waits for
EXPIRED = "expired"                    # the refusal of an invoice past its time (core/node/chanpart.c), nothing saved
# What a start says of a channel it did not bind (core/node/chanpart.c). Until the channel engine holds such a channel's
# records, a payment on it can be paid back and collected both: run condition 8 (Run.taken_up, Run.hold).
UNBOUND = r"\b(chan-bind-refused|chan-terms-refused|chan-index-refused|chan-parked)\b(.*)"
HOLD_BLOCKS = RD.invoice_c(max(RD.DEPTH.values())) + 3 * RD.A     # the longest a forward can be under way: its expiry, and the time to fail it
ORDER_S = 30                                                       # an order no journal shows this long after was never taken
PROGRAM_S = 180                       # a local program's answer that depends on no block
# The payments of the run on regtest, its kills left out: this driver kills nobody.
PAYMENTS = tuple(("host", n, sat) for n, sat in (P.DUSTY,) + P.FIRST) + P.PLAIN + tuple(k[:3] for k in P.KILLED) + (P.LAST,)
SECRET_ARGS = ("--test-entropy-hex", "--test-pay-live", "--test-phrase", "--passphrase")    # never given to a program here


ENDED = ("The coins are in the factory. A start that does not bind a channel can lose a payment that was under way on it, at most the cap "
         "of 10,000 sat a channel, so no program is started again by this driver. A person decides: with a build that holds such a channel's "
         "records, start the four programs on their folders and leave them running past the end date; the host publishes the latest "
         "states, or without the host each member's program sends the distribution and each member gets a third.")


class Refused(RuntimeError):
    """The run does not go on, for a reason with a name."""

    def __init__(self, name, why):
        super().__init__("%s: %s" % (name, why))
        self.name = name


class Again(Exception):
    """The step is run again from its saved state (a program had ended, or a server gave half an answer)."""


def sat_fee(vsize, rate):
    return (vsize * rate + 999) // 1000


class Amounts:
    """The factory's figures at a fee rate (sat per 1,000 vB); at 100 those of solo_factory_regtest.py."""

    def __init__(self, rate=100):
        self.rate = rate
        self.tree_fee, self.distribution_fee = sat_fee(TREE_VB, rate), sat_fee(DISTRIBUTION_VB, rate)
        self.capacity = S.CHANNEL_SAT + L.ANCHOR_SAT + sat_fee(125, rate)
        self.funding = len(MEMBERS) * self.capacity + S.TREE_TXS * (L.ANCHOR_SAT + self.tree_fee)


# ---------------------------------------------------------------- refusals before anything moves

def argument_problem(args):
    """The first refusal the command line alone gives, as (name, why), or None: nothing was started or written."""
    if args.cap_sat > CAP_MAX:
        return "CAP-ABOVE-10000", "a channel's cap of %d sat: at most %d in this run" % (args.cap_sat, CAP_MAX)
    if args.cap_sat != CAP_MAX:
        return "CAP-NOT-THE-BUILD-S", "the build's cap on these channels is %d sat, not %d" % (CAP_MAX, args.cap_sat)
    if args.fee_rate != 0.1 and not args.fee_rate_asked:
        return "FEE-RATE", "%g sat/vB: 0.1 sat/vB, unless the owner asked for another (--fee-rate-asked)" % args.fee_rate
    if not 0.1 <= args.fee_rate <= 10:
        return "FEE-RATE", "%g sat/vB: from 0.1 to 10" % args.fee_rate
    life = args.lifetime + args.wind_down
    if life < LIFE_LEAST or args.lifetime < 1 or args.wind_down < 36:
        return "END-DATE-TOO-NEAR", ("lifetime %d and wind-down %d: together at least %d blocks (the claim delay), the wind-down "
                                     "at least 36, or the host's notice and the payments do not fit before the end date"
                                     % (args.lifetime, args.wind_down, LIFE_LEAST))
    if life > LIFE_MOST:
        return "END-DATE-TOO-FAR", ("lifetime and wind-down of %d blocks: at most %d, since every program must run until then"
                                    % (life, LIFE_MOST))
    if args.fund_sat < COIN_LEAST:
        return "TOO-FEW-COINS", "a coin of %d sat: the host needs %d for the lobby to open" % (args.fund_sat, COIN_LEAST)
    if not args.wallets:
        return "NO-WALLETS", "--wallets names the folder with the four wallets, made and their words checked beforehand"
    return None


def records(dump):
    """[(type, bytes)] of a --test-dump-journal output."""
    out = []
    for line in dump or ():
        if line.startswith("journal-record "):
            kv = dict(w.split("=", 1) for w in line.split()[1:] if "=" in w)
            out.append((int(kv["type"], 16), bytes.fromhex(kv.get("hex", ""))))
    return out


def build_problem(program):
    """Why `program` is not the capped test build, or "". A program does not say its cap, so the sources this driver
    lies in are asked for it here, and the running programs before the first balance (Run.step_terms)."""
    if os.path.basename(program) != "gazpacho-test":
        return "%s is not gazpacho-test" % os.path.basename(program)
    try:
        r = subprocess.run([program, "--help"], capture_output=True, text=True, timeout=60)
        usage = r.stdout + r.stderr
    except (OSError, subprocess.TimeoutExpired) as e:
        return "it does not run (%s)" % type(e).__name__
    missing = [w for w in ("--test-commands", "--test-host-recovery", "--test-dump-journal") if w not in usage]
    if missing:
        return "it has no %s: a release build, or an old one" % ", ".join(missing)
    with open(os.path.join(ROOT, "core", "channel", "chan_engine.c"), encoding="utf-8") as f:
        src = " ".join(f.read().split())
    want = "uint64_t one = channel_sat(e) / 100; return one < %d ? one : %d;" % (CAP_MAX, CAP_MAX)
    return "" if src.count(want) == 1 else "the sources beside this driver do not cap a balance at %d sat" % CAP_MAX


# ---------------------------------------------------------------- keys, pinned as first seen

class Pinned:
    """What pay_ledger.Book asks of pay_wallet.Words, for wallets whose words nobody here knows: each answer is the one
    given first, saved in the run's state, and may not change afterwards. Weaker than the words (a stranger's key that was
    there from the start passes): the same run on regtest holds every key to the words."""

    def __init__(self, seen, save):
        self.seen, self.save = seen, save
        self.script = {}

    def pin(self, what, value):
        if what not in self.seen:
            self.seen[what] = value
            self.save()
        return self.seen[what] == value

    def host_key(self):
        return self.seen.get("host")

    def payout(self, n, script):
        return self.pin("payout." + n, script)

    def node(self, n, key):
        return self.pin("node." + n, key)

    def indexes(self, n, keys):
        return {"host": (keys["host.delayed"], []), n: (keys["member.delayed"], [])}

    def strangers(self, n, o, sat):
        return [k + ", not the one first seen" for k, v in sorted(o.keys.items()) if not self.pin("%s.%s" % (n, k), v)]


class Book(L.Book):
    """pay_ledger.Book, when a member has disappeared for good: its own end cannot be asked any more, so its channel is
    held to the ledger at the host's end alone: the balance in the host's journal, and the commitment that will pay it."""

    def problems(self, v):
        lost = sorted(set(self.bal) & v.gone)
        if not lost:
            return super().problems(v)
        rest = copy.copy(self)
        rest.bal = {n: b for n, b in self.bal.items() if n not in lost}
        rest.given, rest.earned = sum(rest.bal.values()), 0
        out = L.Book.problems(rest, L.View(*[{n: x for n, x in part.items() if n not in lost}
                                            for part in (v.live, v.journal, v.txids, v.raw, v.own, v.paid)], v.gone - set(lost)))
        for n in lost:
            at_host = (v.journal.get(n) or (None, None))[1]
            if at_host != self.bal[n]:
                out.append("%s's channel: the host's journal says %s, ledger %d" % (n, at_host, self.bal[n]))
            out += self._commit_problems(n, v.raw[n], None) if v.raw.get(n) else ["%s's channel: the host holds no commitment" % n]
        if sum(self.bal.values()) != self.given - self.earned:
            out.append("the members hold %d, the host gave %d and earned %d" % (sum(self.bal.values()), self.given, self.earned))
        return out

    def settled(self, v):
        for n, own in v.own.items():
            if own and own[0]:
                self.keys.setdefault(n, own[0].keys)


# ---------------------------------------------------------------- every coin, by outpoint

class Coins:
    """Every output the run's coin became, read from the chain from that coin on: who has it, who spent it, what went to
    fees. COINS.tsv gets a line for each thing that happened, once; a reorganisation that undoes one is a line too."""

    def __init__(self, run):
        self.run, self.rec = run, run.rec

    def line(self, event, what, sat, who):
        path = os.path.join(self.run.ctx.out, "COINS.tsv")
        new = not os.path.exists(path)
        with open(path, "a") as f:
            if new:
                f.write("utc\tstep\tevent\toutput or transaction\tsat\twhose\n")
            f.write("%s\t%s\t%s\t%s\t%d\t%s\n" % (time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), self.run.at, event, what, sat, who))
        self.rec.log("coins", "%s: %s, %d sat, %s" % (event, what, sat, who))

    def who(self, t, i, o):
        """Whose output i of transaction t is, in the run's words."""
        r, at = self.run, "%s:%d" % (t["txid"], i)
        ours = r.book.scripts if r.book else {}
        if (o["value"], o["script"]) == (L.ANCHOR_SAT, L.P2A):
            return "anchor"
        if o["value"] == 0:
            return "data"
        if t["txid"] == r.rec.get("funding_txid"):
            return "the factory" if i == 0 else "change"
        for n, spot in (r.book.funding if r.book else {}).items():
            if at == "%s:%d" % spot:
                return "channel-%s" % n
        for n, raw in r.raws().items():
            if r.book and o["script"] == r.book.host_script(n, raw):
                return "host-%s" % n
        for n, script in ours.items():
            if o["script"] == script:
                return n
        return "tree" if t["txid"] in r.tree_txids(t) else "unnamed"

    def walk(self):
        """(coins, fees, txs) now: {outpoint: {sat, who, by, height}}, {txid: sat}, {txid: parsed}."""
        chain, first = self.run.chain, self.rec["coin"]
        coins, fees, txs, todo = {first: {"sat": self.rec["coin_sat"], "who": "the host's coin"}}, {}, {}, [first]
        while todo:
            at = todo.pop(0)
            txid, vout = at.rsplit(":", 1)
            s = chain.outspend(txid, int(vout)) or {}
            if not s.get("spent"):
                continue
            raw = chain.raw(s["txid"])
            if raw is None:
                raise Again("a server names the spender of %s and has no such transaction" % at)
            t = L.CL.parse_tx(bytes.fromhex(raw))
            ins = ["%s:%d" % (x["prev_txid"], x["prev_vout"]) for x in t["inputs"]]
            if any(x not in coins for x in ins):
                if any(x in coins and coins[x]["who"] != "anchor" for x in ins):
                    raise Refused("UNKNOWN-SPEND", "%s spends %s together with a coin that is not the run's" % (t["txid"], at))
                coins[at]["taken"] = t["txid"]         # a stranger sweeps anchors: anybody may
                continue
            coins[at].update(by=t["txid"], height=(s.get("status") or {}).get("block_height"))
            if t["txid"] in txs:
                continue
            txs[t["txid"]] = t
            fees[t["txid"]] = sum(coins[x]["sat"] for x in ins) - sum(o["value"] for o in t["outputs"])
            for i, o in enumerate(t["outputs"]):
                coins["%s:%d" % (t["txid"], i)] = {"sat": o["value"], "who": self.who(t, i, o)}
                if o["value"]:
                    todo.append("%s:%d" % (t["txid"], i))
        return coins, fees, txs

    def look(self):
        """walk(), and a line for all that is new since the last look."""
        coins, fees, txs = self.walk()
        was, paid = self.rec.get("coins", {}), self.rec.get("coin_fees", {})
        for at, c in coins.items():
            old = was.get(at)
            if old is None and at != self.rec["coin"]:
                self.line("received" if c["who"] in MEMBERS or c["who"].startswith("host-") or c["who"] == "change" else "funded", at, c["sat"], c["who"])
            if c.get("by") and (old or {}).get("by") != c["by"]:
                self.line("spent", "%s by %s" % (at, c["by"]), c["sat"], c["who"])
            elif (old or {}).get("height") and c.get("height") != old["height"]:
                self.line("unburied", "%s by %s, out of block %d" % (at, c["by"], old["height"]) if c.get("by") else at, c["sat"], c["who"])
            if c.get("taken") and (old or {}).get("taken") != c["taken"]:
                self.line("taken", "%s by %s" % (at, c["taken"]), c["sat"], "a stranger took this anchor")
        for txid, fee in fees.items():
            if txid not in paid:
                self.line("fee", txid, fee, "fees")
        for at, old in was.items():
            if at not in coins:
                self.line("undone", at, old["sat"], "%s: its transaction is on no server now" % old["who"])
        for txid, fee in paid.items():
            if txid not in fees:
                self.line("undone", txid, fee, "fees")
        if (coins, fees) != (was, paid):
            self.rec.state["values"].update(coins=coins, coin_fees=fees)
            self.rec.save()
        return coins, fees, txs


# ---------------------------------------------------------------- the parties

class World:
    """The driver's World with each data folder in --wallets and its logs under PRIVATE/. made(drv) gives the class."""

    @staticmethod
    def made(drv):
        class PayWorld(drv.World):
            wallets = None

            def args(self, who, role):
                a = super().args(who, role)
                a[a.index("--data-dir") + 1] = os.path.join(self.wallets, who)
                return a
        return PayWorld


class Life(P.Steps):
    """The run's own programs as pay_steps.Steps: its calls and its comparison, over programs that may end and come back,
    and blocks nobody here makes."""
    real = True

    def __init__(self, run):
        self.run, self.exe, self.work, self.rt = run, run.ctx.program, run.ctx.private, None
        self.host = H.Party("host", "host")
        self.members = {n: H.Party(n, "member") for n in MEMBERS}
        self.fail_codes, self.hosts, self.probe = {}, [], None
        self.gone = set(run.rec.get("gone", []))
        self.hkey = run.rec.get("hkey")
        self.check = run.check
        HP.check = run.check
        for n, c in run.rec.get("channels", {}).items():
            self.members[n].chan, self.members[n].id = c["name"], c["id"]

    def folder(self, party):
        return os.path.join(self.run.ctx.args.wallets, party.name)

    def dump(self, party):
        """Its journal, read from a copy of the folder of a program that runs on: a file that came or went while it was
        copied is no answer, and no answer is never read as an empty journal."""
        for _ in range(20):
            try:
                lines = super().dump(party)
            except shutil.Error:
                lines = None
            if lines is not None:
                return lines
            time.sleep(0.3)
        raise Again("%s's journal could not be read" % party.name)

    def check_money(self, step):
        self.run.watch()                               # a program that ended is no disagreement: it is started again first
        return super().check_money(step)

    def up(self, name):
        p = self.party(name).proc
        return p is not None and p.p.poll() is None

    def view(self):
        """pay_steps.Steps.view, asking nothing of a member that disappeared; the host's commitment from its journal."""
        live, txids, here = {}, {}, [p for p in self.parties() if p.name == "host" or p.name not in self.gone]
        for n, m in self.members.items():
            a = self.status(m.proc, m.id) if self.up(n) else {}
            b = self.status(self.host.proc, m.id) if self.up("host") else {}
            live[n] = tuple(int(s["member_balance"]) if "member_balance" in s else None for s in (a, b))
            txids[n] = ((b.get("own_txid"), a.get("other_txid")), (a.get("own_txid"), b.get("other_txid")))
        dumps = {p.name: self.dump(p) for p in here}
        own = {n: tuple(OC.own(dumps.get(w), m.id, self.real) for w in (n, "host")) for n, m in self.members.items()}
        held = {w: OC.balances(d) for w, d in dumps.items()}
        journal = {n: tuple(held.get(w, {}).get(m.id) for w in (n, "host")) for n, m in self.members.items()}
        raw = {n: x[1].hex if x[1] else None for n, x in own.items()}
        return L.View(live, journal, txids, raw, own, {w: self.journal_money(self.party(w), d)[1] for w, d in dumps.items()}, self.gone)


class Run:
    def __init__(self, ctx, drv):
        self.ctx, self.drv, self.rec, self.chain, self.args = ctx, drv, ctx.rec, ctx.chain, ctx.args
        self.at, self.failed, self.book, self.life = "start", [], None, None
        self.sat = Amounts(round(self.args.fee_rate * 1000))
        self.coins, self.w, self.t, self.said, self.again = Coins(self), None, None, {}, {}
        self.seen = None                              # the last tip read
        self.poll = self.chain.pause_s
        self.near = min(5, self.poll)                 # between two looks at our own programs

    # ---- saying and saving ------------------------------------------------

    def check(self, cond, what):
        self.rec.log("check", ("ok: " if cond else "NOT: ") + what)
        if not cond:
            self.failed.append(what)
        return bool(cond)

    def must(self, cond, name, why):
        if not cond:
            raise Refused(name, why)

    def own(self, step):
        """What the step has saved of itself so far; keep() saves it again."""
        return self.rec.state["values"].setdefault("step_" + step.replace("-", "_"), {})

    def keep(self, point=None, **values):
        self.rec.state["values"].update(values)
        self.rec.save()
        if point:
            self.rec.point("%s:%s" % (self.at, point))

    def secret_file(self, name):
        """A file of the run's that is not for showing: invoices."""
        return os.path.join(self.ctx.private, name)

    def invoices(self, **new):
        """{payment: [its invoices, decoded, hex]}, saved before any of them is paid."""
        path = self.secret_file("invoices.json")
        have = {}
        if os.path.exists(path):
            with open(path) as f:
                have = json.load(f)
        if new:
            have.update(new)
            with open(os.open(path + ".tmp", os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w") as f:
                json.dump(have, f)
                f.flush()
                os.fsync(f.fileno())
            os.replace(path + ".tmp", path)
        return have

    # ---- waiting ----------------------------------------------------------

    def tip(self):
        """The tip, asked again at most twice in a --poll-s: the public servers are not ours."""
        self.seen = self.chain.tip()
        return self.seen

    def rarely(self, what, ask):
        """ask(), at most once in a --poll-s while it gives nothing."""
        at, got = self.said.get(what, (0, None))
        if not got and time.time() - at >= self.poll:
            got = ask()
            self.said[what] = time.time(), got
        return got

    def wait(self, cond, why, want=None, local=False):
        """Until cond() gives something true: that. By height and never by a clock: it ends when what it waits for is
        there, or when cond() refuses. Every program that should run is started again when it ended meanwhile. No server
        for longer than the driver's patience does not end it either: the programs must live on until the end date."""
        start, said, tip, moved = time.time(), 0, None, time.time()
        while True:
            try:
                self.watch()
                got = cond()
                if got:
                    return got
                now = self.tip()
                if now != tip:
                    tip, moved = now, time.time()
            except (self.drv.NetworkDown, Again) as e:
                self.rec.log("driver", "waiting on: %s" % e)
            if time.time() - said >= (SAY_S if said else 0):
                said = time.time()
                self.rec.log("wait", "%s; %s the tip is %s; %d min so far, the last block seen %d min ago" % (
                    why, "" if want is None else "it needs height %d," % want, tip, (said - start) // 60, (said - moved) // 60))
            time.sleep(self.near if local else self.poll)

    def to(self, height, why):
        return self.wait(lambda: self.tip() >= height, why, height)

    def buried(self, txid, depth, why):
        """Until `txid` is `depth` deep on every server. It may leave its block again: then the wait goes on. Nothing is
        sent by the driver. Refused when another transaction spends the same coin."""
        seen = {}

        def deep():
            n = self.chain.confirmations(txid)
            if n != seen.get("n"):
                if n < seen.get("n", 0):
                    self.rec.log("chain", "REORGANISATION: %s had %d confirmations and has %d; waiting for it again, nothing is "
                                 "funded or paid again" % (txid, seen["n"], n), self.tip())
                    if self.rec.done("coin"):
                        self.coins.look()
                seen["n"] = n
            if n == 0 and self.chain.raw(txid) is None and not seen.get("lost"):
                seen["lost"] = True
                self.rec.log("chain", "%s is in no block and no server's mempool: the program that made it sends it again" % txid)
            seen["st"] = self.chain.tx_status(txid) if n >= depth else {}
            return bool(seen["st"].get("confirmed"))          # it may have left its block since it was counted
        self.wait(deep, why)
        st = seen["st"]
        self.rec.state["values"].setdefault("blocks", {})[txid] = [st.get("block_height"), st.get("block_hash"), depth]
        self.rec.save()

    def still_there(self):
        """Before a step: every transaction an earlier step waited for is still as deep as it was asked to be."""
        for txid, (height, block, depth) in sorted(self.rec.get("blocks", {}).items()):
            st = self.chain.tx_status(txid)
            if st.get("confirmed") and st.get("block_hash") == block:
                continue
            self.rec.log("chain", "REORGANISATION: %s was in block %s and is %s" % (
                txid, height, "in block %s now" % st["block_height"] if st.get("confirmed") else "in none now"), self.tip())
            self.buried(txid, depth, "%s buried again after a reorganisation" % txid[:16])
        fund = self.rec.get("funding_txid")
        if fund:
            s = self.chain.outspend(*self.drv.tuple_coin(self.rec["coin"])) or {}
            self.must(not s.get("spent") or s["txid"] == fund, "ANOTHER-FUNDING",
                      "the run's coin is spent by %s, not by the funding %s" % (s.get("txid"), fund))

    # ---- the programs -----------------------------------------------------

    def leftovers(self):
        """The programs of a driver that was killed: they still hold their folders and the host's port. Stopped by the
        process ids saved when they were started, and only while that id is still one of our programs on our folder."""
        path, alive = self.secret_file("programs.json"), {}
        if os.path.exists(path):
            with open(path) as f:
                for who, pid in sorted(json.load(f).items()):
                    try:
                        with open("/proc/%d/cmdline" % pid, "rb") as g:
                            words = g.read().decode(errors="replace").split("\0")
                    except OSError:
                        continue
                    if os.path.join(self.args.wallets, who) not in words or "--data-dir" not in words:
                        continue
                    alive[who] = pid
        if alive and self.rec.done("terms"):
            self.open_world()
            for who in PARTIES:                        # one that ended is started, or what is under way cannot end
                if who not in self.life.gone and who not in alive:
                    self.start(who)
            self.hold("the programs of the stopped driver are stopped")
        for who, pid in alive.items():
            self.rec.log("driver", "%s's program of the stopped driver still runs: stopped first" % who)
            with contextlib.suppress(ProcessLookupError):
                os.kill(pid, signal.SIGTERM)
                end = time.time() + 60
                while os.path.exists("/proc/%d" % pid) and time.time() < end:
                    time.sleep(0.2)
                os.kill(pid, signal.SIGKILL)
                time.sleep(0.5)

    def start(self, who, *extra):
        f = self.life
        self.must(os.path.isdir(f.folder(f.party(who))), "WALLET-FOLDER-GONE", "%s's folder is not there; if it never comes back, "
                  "go on with --gone %s" % (who, who))
        if who == "host":
            p = self.w.host("--test-host-recovery", *self.chain.fast_args(), *extra)
        else:
            p = self.w.member(who, "--member-signing", "auto", *self.chain.fast_args(), *extra)
        f.party(who).proc = p
        self.must(not any(a.split("=")[0] in SECRET_ARGS for a in p.p.args), "SECRET-IN-ARGUMENTS", "a program was given a secret or a stand-in")
        pids = {n: f.party(n).proc.p.pid for n in PARTIES if f.party(n).proc is not None and f.up(n)}
        with open(self.secret_file("programs.json"), "w") as g:
            json.dump(pids, g)
        if not lobby.started(p):
            self.rec.log("driver", "%s's program did not start" % who)
            return False
        if who == "host":
            if f.hkey is None:
                f.hkey = self.w.hkey
                self.keep(hkey=f.hkey)
            self.must(self.w.hkey == f.hkey, "ANOTHER-WALLET", "the host's folder holds another wallet than at the run's start")
        elif self.rec.done("live"):
            m = p.wait_for(r"chan-resumed channel=(\w+)|" + UNBOUND, timeout=PROGRAM_S)
            if m is not None and m.group(1) is None:
                self.taken_up(who)
            if m is None or m.group(1) is None:
                self.rec.log("driver", "%s's program took up no channel" % who)
                return False
            f.party(who).chan = f.party(who).chan or m.group(1)
        if self.rec.done("terms") and "last_raws" not in self.rec.state["values"]:
            for n in MEMBERS if who == "host" else (who,):
                p.wait_for(r"chan-resumed channel=%s |%s" % (f.members[n].chan, UNBOUND), timeout=PROGRAM_S)
        self.taken_up(who)
        return True

    # ---- run condition 8: a channel a start did not bind, and a forward under way

    def held_payment(self):
        """The members whose channel has held a payment, or may have: one of its invoices was saved, and may have been sent."""
        return {n for name in self.invoices() for n in PAYMENTS[int(name[4:]) - 1][:2] if n != "host"}

    def taken_up(self, who):
        """Ends the run, for good, when `who`'s program said at a start that it did not bind a channel that has held a payment."""
        p, held = self.life.party(who).proc, self.held_payment()
        if p is None or not held:
            return
        with p.cv:
            said = [m for m in (re.search(UNBOUND, x) for x in p.lines) if m]
        names = {m.chan: n for n, m in self.life.members.items()}
        for m in said:
            kv = dict(x.split("=", 1) for x in m.group(2).split() if "=" in x)
            if "channel" in kv:
                n = names.get(kv["channel"])
                ours = n is None or n in held
            else:                                      # a reservation's line names no channel: any of this factory's counts
                n, ours = None, self.rec["terms"]["scope"].startswith(kv.get("scope", ""))
            if ours:
                why = "%s's program said %s of %s channel, which has held a payment" % (who, m.group(1), "%s's" % n if n else "a")
                self.keep(ended=why)
                raise Refused("CHANNEL-NOT-TAKEN-UP", why + "; the run is ended, and no driver takes it up again")

    def under_way(self, unseen=True):
        """What is pending, in any party's journal: a payment its payer waits for, or one on a commitment. A journal that
        cannot be read counts as one; so does, if `unseen`, a saved invoice its payer's journal does not show: it may be
        ordered and not written down yet."""
        if not self.rec.done("terms") or not self.invoices():
            return []
        f, out = self.life, []
        for p in f.parties():
            if p.name in f.gone or not os.path.isdir(f.folder(p)):
                continue
            try:
                dump = f.dump(p)
            except Again as e:
                out.append(str(e))
                continue
            pays = f.journal_money(p, dump)[1]
            out += ["payment %s of %s" % (ref, p.name) for ref, st in pays.items() if st == "pending"]
            for name, refs in self.invoices().items() if unseen else ():
                if PAYMENTS[int(name[4:]) - 1][0] == p.name and refs and not self.rec.done(name) and refs[-1][:16] not in pays:
                    out.append("%s, perhaps ordered" % name)
            for n in MEMBERS if p.name == "host" else (p.name,):
                o = OC.own(dump, f.members[n].id, f.real)
                out += ["a payment on %s's channel, at %s" % (n, p.name)] if o and o.pending else []
        return out

    def hold(self, what):
        """Before this driver stops any program: until no forward is under way, since a program that does not bind every
        channel at its next start could lose it. No longer than one can last, by height."""
        start, said, by = time.time(), 0, None
        while True:
            left = self.under_way(unseen=time.time() - start < ORDER_S)
            if not left:
                return
            if time.time() - said >= (SAY_S if said else 0):
                said = time.time()
                self.rec.log("wait", "a forward is under way (%s): nothing is stopped until it has ended; then %s" % ("; ".join(left[:3]), what))
            if time.time() - start > 10 * self.poll:
                try:
                    tip = self.tip()
                    by = by or tip + HOLD_BLOCKS
                    if tip > by:
                        self.rec.log("driver", "past %d, %d blocks later, it can be under way no more, whatever the journals say" % (by, HOLD_BLOCKS), tip)
                        return
                except (self.drv.NetworkDown, RuntimeError) as e:
                    self.rec.log("driver", "waiting on: %s" % e)
            time.sleep(self.near)

    def stop(self, who, what):
        """The one way this driver stops a program of the run on purpose."""
        if self.life.up(who):
            self.hold("%s's program is stopped (%s)" % (who, what))
        self.life.party(who).proc.stop()

    def expected_up(self):
        return [n for n in PARTIES if n not in self.life.gone] if self.life and self.life.host.proc else []

    def watch(self):
        """Every program that should run does, or is started again on its folder; and each has taken up its channels."""
        for who in self.expected_up():
            p = self.life.party(who).proc
            self.taken_up(who)
            if p is None or self.life.up(who):
                continue
            self.again[who] = self.again.get(who, 0) + 1
            self.must(self.again[who] <= RESTARTS, "PROGRAM-KEEPS-ENDING", "%s's program ended %d times in the step %s (the last with %s); "
                      "if it never comes back, go on with --gone %s" % (who, self.again[who], self.at, p.p.returncode, who))
            self.rec.log("driver", "%s's program ended (%s): started again on its folder (%d)" % (who, p.p.returncode, self.again[who]))
            self.start(who)

    def all_up(self):
        """Every program of the run started, the host first."""
        f = self.life
        for who in PARTIES:
            if who in f.gone or f.up(who):
                continue
            while not self.start(who):
                self.stop(who, "its start did not end")
                self.again[who] = self.again.get(who, 0) + 1
                self.must(self.again[who] <= RESTARTS, "PROGRAM-KEEPS-ENDING", "%s's program does not start; see its log under PRIVATE/" % who)

    # ---- the steps --------------------------------------------------------

    def steps(self):
        """[(name, what it does, how the coins come back if the run is given up there)]. A step's work is its method,
        step_<the name before any dash>."""
        coin = "Nothing was funded. The coin is at the host's first receive address: the host's 24 words open it in any BIP 86 wallet (m/86'/1'/0'/0/0)."
        inside = ("The factory holds the money and the host's change is at its own change address. Start the four programs again on their folders "
                  "(the same command does it) before {start} and leave them running: the host publishes every member's latest state by itself "
                  "and each member gets its balance. If the host never comes back, each member's program sends the distribution at {end}, "
                  "and each member gets a third. Without any program running after {end}, nobody is paid until one runs again.")
        last = ("Leave the programs running until every commitment is {depth} deep. A member's coin is at a receive address of its own words. The host's "
                "outputs are to keys of its words that only its own program can spend, 144 blocks after the commitment: this build has no sweep for "
                "them, so keep the host's folder and words.")
        out = [("preflight", "every refusal, before anything moves", "Nothing was moved."),
               ("coin", "the host's coin, asked for once", "If the coin was asked for: " + coin),
               ("opening", "the lobby, the round and the funding", coin + " If the funding was sent, as in the next step."),
               ("live", "the funding buried, every party Live", inside),
               ("terms", "the end date, the cap and the channels at every party", inside)]
        for i, (a, b, sat) in enumerate(PAYMENTS, 1):
            out.append(("pay-%02d" % i, "%s pays %s %d sat" % (a, b, sat), inside))
        return out + [("shut", "a payment too close to the end date is refused", inside),
                      ("end", "the end date: %s" % ("the host publishes every latest state" if self.ending() == "stays" else "the host is gone, the members are paid"),
                       inside if self.ending() == "gone" else last),
                      ("received", "each member's own wallet shows its coin", last),
                      ("sum", "every satoshi, counted twice", last)]

    def ending(self):
        return "gone" if self.args.ending == "gone" or "host" in (self.rec.get("gone") or []) else "stays"

    def recovery(self, text):
        e = self.rec.get("E")
        return text.format(start="height %d" % (e - RD.NOTICE_LEAD - 28) if e else "the last 172 blocks before the end date",
                           end="the end date%s" % (", height %d" % e if e else ""), depth=BURIAL)

    def go(self):
        rec, a = self.rec, self.args
        self.must(not rec.get("ended"), "CHANNEL-NOT-TAKEN-UP", "this run was ended: %s. %s" % (rec.get("ended"), ENDED))
        if a.gone:
            self.must(a.gone in PARTIES, "GONE-WHO", "--gone names host, m1, m2 or m3")
            self.must(rec.done("terms"), "GONE-TOO-SOON", "no channel is known yet: give this run up (RECOVERY.txt) and start another")
            rec.log("driver", "%s is given up for good: its program is never started again" % a.gone)
            self.keep(gone=sorted(set(rec.get("gone", [])) | {a.gone}))
        try:
            self.leftovers()
            for name, what, back in self.steps():
                if rec.done(name):
                    continue
                self.at, self.again = name, {}
                with open(os.path.join(self.ctx.out, "RECOVERY.txt"), "w") as f:
                    f.write("The run is at the step %s (%s).\nIf it is given up here: %s\n" % (name, what, self.recovery(back)))
                rec.log("step", "%s: %s" % (name, what))
                rec.point("%s:begin" % name)
                self.step(name)
                rec.point("%s:unsaved" % name)
                rec.finish(name)
        except BaseException as e:
            text = next((b for n, _, b in self.steps() if n == self.at), "Nothing was moved.")
            if not isinstance(e, self.drv.TestRestart):
                if rec.get("ended"):
                    text = ENDED
                    with open(os.path.join(self.ctx.out, "RECOVERY.txt"), "w") as f:
                        f.write("The run was ended at the step %s: %s.\n%s\n" % (self.at, rec["ended"], ENDED))
                    rec.log("driver", ENDED)
                else:
                    rec.log("driver", "the run stands at the step %s. The same command goes on there. If it is given up: %s" % (self.at, self.recovery(text)))
                if self.life and self.life.host.proc:
                    self.hold("the driver ends, and its programs with it")
            raise
        finally:
            shutil.rmtree(os.path.join(self.ctx.private, "jcopy"), ignore_errors=True)
        lost, unmade = sorted(rec.get("gone", [])), rec.get("unmade", [])
        rec.log("run", "GOOD: every step done, every satoshi named%s%s" % (
            "; gone for good: %s" % ", ".join(lost) if lost else "", "; not made for that: %s" % ", ".join(unmade) if unmade else ""))

    def step(self, name):
        """One step, run again from its saved state when a program had ended under it; any other failed check ends the run."""
        f = getattr(self, "step_" + name.split("-")[0])
        for _ in range(RESTARTS + 1):
            self.failed, half = [], False
            try:
                if name not in ("preflight", "coin", "opening"):
                    self.load()
                    self.still_there()
                f(name)
                if self.rec.done("coin") and not self.failed:
                    self.coins.look()
            except Again as e:
                half = True
                self.failed.append(str(e))
            except (BrokenPipeError, OSError) as e:
                if isinstance(e, self.drv.NetworkDown) or not self.down():
                    raise
                self.failed.append("%s: %s" % (type(e).__name__, e))
            if not self.failed:
                return
            if not self.down() and not half:
                break
            self.rec.log("driver", "%s: the step %s goes on from what it saved" % (
                "a program had ended, and is started again" if self.down() else self.failed[-1], name))
            self.watch()
        raise Refused("STEP-FAILED", "%s: %s" % (name, "; ".join(self.failed[:3])))

    def down(self):
        return [n for n in self.expected_up() if not self.life.up(n)] if self.life else []

    def load(self):
        """What a step needs of the earlier ones, from state.json alone: the programs, the terms, the ledger."""
        rec = self.rec
        if self.life is None:
            self.open_world()
        self.all_up()
        if self.book is None and rec.done("terms"):
            self.book = self.make_book()
            for kind, *e in rec.get("book", []):
                getattr(self.book, kind)(*e)
            self.book.funding = {n: tuple(c["at"]) for n, c in rec["channels"].items()}
            self.life.book = self.book
            probe = next((x for x in self.invoices().values() if x), None)
            self.life.probe = bytes.fromhex(probe[0]) if probe and self.book.given else None

    def make_book(self):
        fees = dict(lobby.parse_tlv(bytes.fromhex(self.rec["terms"]["current"])))
        seen = self.rec.state["values"].setdefault("keys_seen", {"host": self.life.hkey})
        b = Book(MEMBERS, self.sat.capacity, *(int.from_bytes(fees[k], "big") for k in (66, 68)), Pinned(seen, self.rec.save),
                 rate=self.sat.rate, cap=self.args.cap_sat)
        b.scripts = dict(self.rec.get("scripts", {}))
        return b

    def open_world(self):
        w = World.made(self.drv)
        w.wallets = self.args.wallets
        self.w = w(self.ctx.program, self.ctx.private, self.chain, hkey=self.rec.get("hkey"), port=self.rec.get("host_port"))
        self.life = Life(self)

    # ---- 1. preflight

    def step_preflight(self, _):
        rec, a = self.rec, self.args
        bad = argument_problem(a)
        self.must(bad is None, *(bad or ("", "")))
        self.must(a.chain in ("signet", "regtest"), "WRONG-CHAIN", "this run is for signet, or a regtest chain that plays it")
        self.chain.prove_all()                        # NotSignet, WRONG-CHAIN by name, when a server is of another chain
        why = build_problem(self.ctx.program)
        self.must(not why, "NOT-THE-CAPPED-TEST-BUILD", why)
        gzp_harness.LAST_TEST_EXE = self.ctx.program
        self.open_world()
        for who in PARTIES:
            folder = self.life.folder(self.life.party(who))
            self.must(os.path.exists(os.path.join(folder, "identity")), "NO-WALLETS", "%s has no wallet under --wallets" % who)
            with open(os.path.join(folder, "identity")) as f:
                role, network = f.read().split()
            self.must(network == a.chain, "WRONG-CHAIN", "%s's wallet is for %s, the run on %s" % (who, network, a.chain))
            self.must(role == ("host" if who == "host" else "member"), "NO-WALLETS", "the wallet at %s is a %s's" % (who, role))
            dump = H.Factory.dump(self.life, self.life.party(who))
            self.must(dump is not None, "NO-WALLETS", "%s's wallet does not open with the run's passphrase file" % who)
            self.must(any(t == REC_WORDS_CHECKED for t, _ in records(dump)), "BACKUP-NOT-CONFIRMED",
                      "%s's 24 words were never checked: open that wallet and do its backup check first" % who)
        tip = self.tip()
        low, high = RD.end_bounds(tip, a.lifetime + a.wind_down, max(RD.DEPTH.values()))
        rec.log("driver", "every wallet's words are checked; the build is the capped test build; an opening now would end between %d and %d, in %d to %d blocks"
                % (low, high, low - tip, high - tip), tip)

    # ---- 2. the coin

    def step_coin(self, _):
        rec, drv = self.rec, self.drv
        if self.life is None:
            self.open_world()
        if not rec.done("address"):
            port = rec.get("host_port") or drv.lobby_port(self.ctx.out)
            self.must(port is not None, "NO-PORT", "no free port for the host")
            self.w.port = port
            addr = self.w.host_address()
            self.must(addr is not None, "NO-ADDRESS", "the host's program gave no receive address")
            rec.finish("address", host_address=addr, host_port=port)
        drv.fund_host(rec, self.chain, rec["host_address"], self.args.fund_sat, self.args.funding_checked)
        self.buried(rec["coin"].split(":")[0], BURIAL, "the host's coin %s buried" % rec["coin"])

    # ---- 3. the opening

    def coin_spender(self):
        """The transaction that spends the run's coin, mempools counted, or None: the funding, whoever's log was lost."""
        got = self.chain.ask("/tx/%s/outspend/%d" % self.drv.tuple_coin(self.rec["coin"]), valid=lambda st, b: json.loads(b) if st == 200 else None)
        spent = [x["txid"] for x in (json.loads(b) for st, b in got.values() if st == 200) if x.get("spent")]
        return spent[0] if spent else None

    def terms(self):
        t = slice1.Terms(self.w.hkey, LOBBY_S, lifetime=self.args.lifetime)
        change = {28: self.args.wind_down.to_bytes(4, "big"), 30: S.CHANNEL_SAT.to_bytes(8, "big"), 32: self.sat.rate.to_bytes(4, "big")}
        t.outer = lobby.tlv(*[(k, change.get(k, v)) for k, v in lobby.parse_tlv(t.outer)])
        return D2.design2(t)

    def saved_terms(self):
        x = self.rec["terms"]
        return SimpleNamespace(outer=bytes.fromhex(x["outer"]), current=bytes.fromhex(x["current"]), scope=bytes.fromhex(x["scope"]), tag=x["scope"][:8])

    def lobby_state(self, who, tag):
        """The newest state of this lobby the running program said, or 0."""
        p = self.life.party(who).proc
        with p.cv:
            for line in reversed(p.lines):
                m = re.search(r"lobby scope=%s role=\w+ state=(\d+)" % tag, line)
                if m:
                    return int(m.group(1))
        return 0

    def step_opening(self, name):
        rec, f = self.rec, None
        if self.life is None:
            self.open_world()
        f, mine = self.life, self.own(name)
        self.all_up()
        while True:
            fund = self.coin_spender()
            if fund:
                break
            f.host.proc.wait_for(r"wallet-coins count=1 total_sat=%d\b" % self.args.fund_sat, timeout=self.ctx.slow(60, 900))
            if "terms" not in rec.state["values"] or mine.get("over"):
                # A new lobby: only here, and only with the coin unspent, so an older one's funding could only take the same coin.
                t = self.terms()
                mine.update(over=False, tries=mine.get("tries", 0) + 1, tip=self.tip())
                self.keep("terms", terms={"outer": t.outer.hex(), "current": t.current.hex(), "scope": t.scope.hex()})
                rec.log("host", "opens lobby %s, try %d" % (t.tag, mine["tries"]), mine["tip"])
            t = self.saved_terms()
            h = f.host.proc
            h.wait_for(r"(?:lobby|slot-opened) scope=%s" % t.tag, timeout=10)
            if not self.lobby_state("host", t.tag) and not h.count(r"slot-opened scope=%s" % t.tag):
                self.must(self.drv.open_lobby(self.ctx, self.w, h, t, r"wallet-coins count=1 total_sat=%d" % self.args.fund_sat),
                          "LOBBY-NOT-OPENED", "the host's program did not open the lobby")
                rec.point("opening:opened")
            for n, m in f.members.items():
                if not m.proc.count(r"slot-opened scope=%s .*role=member|lobby scope=%s role=member" % (t.tag, t.tag)):
                    self.w.join(m.proc, t, lobby.conditions(max_tree_feerate=max(5000, self.sat.rate)))
            rec.point("opening:joined")
            fund = self.wait(lambda: self.round_end(t), "the round signed and the funding sent", local=True)
            if fund != "over":
                break
            self.must(mine["tries"] < TRIES, "NO-ROUND", "%d lobbies ended without a funding; the coin %s is unspent" % (TRIES, rec["coin"]))
            self.must(self.coin_spender() is None, "ANOTHER-FUNDING", "the lobby ended and the coin is spent")
            mine["over"] = True
            self.keep()
        self.keep("funded", funding_txid=fund)
        rec.log("host", "funding %s, sent by the host's program" % fund, self.tip())

    def round_end(self, t):
        """The funding's txid once the coin is spent; "over" when the lobby ended without it; None while it runs. A refusal of
        the build is not tried again."""
        f = self.life
        for who in PARTIES:
            m = f.party(who).proc.find(S.REFUSAL)[1]
            self.must(m is None, "REFUSED-BY-THE-PROGRAM", "%s at %s; nothing was broadcast by this driver, the coin %s is %s" % (
                m.group(1) if m else "", who, self.rec["coin"], "spent" if self.coin_spender() else "unspent"))
        st = self.lobby_state("host", t.tag)
        if st in (CANCELLED, FAILED):
            return self.coin_spender() or "over"
        return self.rarely("coin", self.coin_spender)

    # ---- 4. Live

    def step_live(self, _):
        rec, f = self.rec, self.life
        t = self.saved_terms()
        fund = self.coin_spender()
        if fund != rec["funding_txid"]:
            # Forgotten by every mempool, or replaced by a transaction of the host's: the coin is the run's one coin, so this is still the one funding.
            fund = self.wait(self.coin_spender, "the funding %s in a mempool or a block again" % rec["funding_txid"][:16])
            self.keep(funding_txid=fund)
        self.buried(fund, BURIAL, "the funding %s buried" % fund)
        tx = L.CL.parse_tx(bytes.fromhex(self.chain.raw(fund)))
        outs, n = [o["value"] for o in tx["outputs"]], L.CL.parse_tx(bytes.fromhex(self.chain.raw(fund)))
        self.must(outs[0] == self.sat.funding and len(outs) == 2, "WRONG-FUNDING", "the funding pays %s, the factory needs %d and one change" % (outs, self.sat.funding))
        fee, vsize = rec["coin_sat"] - sum(outs), n["vsize"]
        self.must(fee == sat_fee(vsize, self.sat.rate), "WRONG-FUNDING", "its fee is %d sat for %d vB, not %g sat/vB" % (fee, vsize, self.sat.rate / 1000))
        self.wait(lambda: all(self.lobby_state(w, t.tag) == ACTIVE for w in PARTIES if w not in f.gone), "every party Live by its own view", local=True)
        self.keep(change="%s:1" % fund, fund_fee=fee)

    # ---- 5. the terms at every party

    def step_terms(self, _):
        rec, f = self.rec, self.life
        for who in PARTIES:                                   # each started on its folder: the factory as it is saved
            if who not in f.gone and not f.party(who).proc.count(r"chan-resumed channel="):
                self.stop(who, "it is started again on its folder")
        self.all_up()
        scope, ends, scripts, dumps = self.saved_terms().scope, {}, {}, {}
        for who in PARTIES:
            if who in f.gone:
                continue
            dumps[who] = f.dump(f.party(who))
            got = S.proposal(SimpleNamespace(work=os.path.join(f.work, "jcopy"), exe=f.exe), who, scope) or {}
            ends[who] = int.from_bytes(got.get(S.P_END, b""), "big")
            if who != "host":
                own = [D2.fields(b) for kind, b in records(dumps[who]) if kind == D2.REC_PAYOUT_INDEX]
                own = [x for x in own if x.get(2) == scope]
                scripts[who] = own[-1][6].hex() if own else None
        self.must(len(set(ends.values())) == 1 and ends["host"], "END-DATES-DIFFER", "each party saved its own: %s" % ends)
        end = ends["host"]
        life = self.args.lifetime + self.args.wind_down       # the round was no earlier than its lobby, and no later than its funding's block
        low, high = RD.end_bounds(self.own("opening")["tip"], life, 2)[0], RD.end_bounds(rec["blocks"][rec["funding_txid"]][0], life, 2)[1]
        self.must(low <= end, "END-DATE-TOO-NEAR", "%d; the terms give %d at the earliest" % (end, low))
        self.must(end <= high, "END-DATE-TOO-FAR", "%d; the terms give %d at the latest" % (end, high))
        self.keep(E=end, scripts=scripts)
        self.book = f.book = self.make_book()
        channels = {}
        for n, m in f.members.items():
            for state in [x for x in (OC.own(dumps["host"], c, True) for c in OC.balances(dumps["host"])) if x]:
                at = (state.outpoint[0][::-1].hex(), state.outpoint[1])
                if OC.name(*at, True) == m.chan:
                    channels[n] = {"name": m.chan, "id": OC.channel_id(*at), "at": list(at)}
                    m.id, self.book.funding[n] = channels[n]["id"], at
            self.must(n in channels, "NO-CHANNEL", "the host's journal holds no channel %s of %s" % (m.chan, n))
        self.must(len({tuple(c["at"]) for c in channels.values()}) == 3, "NO-CHANNEL", "the three channels are not three outputs")
        for n, m in f.members.items():
            for who, p in ((n, m.proc), ("host", f.host.proc)):
                got = p.wait_for(r"chan-terms channel=%s .*\bend=(\d+)\b" % m.chan, timeout=PROGRAM_S)
                self.must(got is not None and int(got.group(1)) == end, "END-DATES-DIFFER", "%s counts %s's channel to %s, not %d" % (who, n, got and got.group(1), end))
        f.check_money("every balance 0")
        for n in f.members:                                   # the build's own cap, before any balance: one satoshi over it is refused
            self.local(lambda: f._call(f.members[n].proc, P.C.PAY_INVOICE, (12, H.u64(self.args.cap_sat + 1)), (14, H.u64(3600))),
                       lambda r: r[1] and not (r[1][0] == 409 and r[2] in P.WAIT), "%s ready to take payments" % n)
            self.must(self.answer[1][0] == 409 and self.answer[2] == "above_receivable", "CAP-ABOVE-10000",
                      "%s's program would take %d sat (%s %s)" % (n, self.args.cap_sat + 1, self.answer[1], self.answer[2]))
        self.keep(channels=channels)
        rec.log("driver", "the end date is %d; the host may start to publish from %d at the earliest" % (end, end - 63), self.tip())

    def local(self, ask, good, why):
        """ask() until good() likes the answer, kept in self.answer: our own programs', on this machine."""
        def one():
            self.answer = ask()
            return good(self.answer)
        return self.wait(one, why, local=True)

    # ---- 6. a payment

    def depth(self, n):
        at = [x[0] for x in self.book.funding.values()]
        return at.count(self.book.funding[n][0]) if n in self.book.funding else None

    def state_of(self, payer, inv):
        """What the payer's journal says of this invoice: None (never sent), pending, done or failed."""
        return self.life.journal_money(self.life.party(payer))[1].get(inv[:8].hex())

    def step_pay(self, name):
        f, (payer, payee, sat), mine = self.life, PAYMENTS[int(name[4:]) - 1], self.own(name)
        lost = [x for x in (payer, payee) if x in f.gone]
        refs = self.invoices().get(name, [])
        sent = payer not in f.gone and any(self.state_of(payer, bytes.fromhex(x)) for x in refs)
        if "host" in f.gone or (lost and not sent):
            entry = self.left_by(name, payer, payee, sat, refs) if payer in f.gone and refs and "host" not in f.gone else None
            if entry is None:
                self.rec.log("pay", "%s: not made, %s is gone" % (name, " and ".join(lost or ["host"])))
                self.keep(unmade=sorted(set(self.rec.get("unmade", [])) | {name}))
            return self.pay_done(name, entry)
        for n in range(len(refs) or 1, TRIES + 1):
            inv = bytes.fromhex(refs[n - 1]) if len(refs) >= n else None
            state = self.state_of(payer, inv) if inv else None
            if state is None:
                if self.too_late(name, payer, payee):
                    return self.pay_done(name, None)
                inv = inv or self.new_invoice(name, payee, sat, refs)
                if inv is None or not self.order_once(name, payer, payee, sat, inv):
                    return None                        # a failed check: the step is run again, or ends the run
                if self.state_of(payer, inv) is None and self.answer[2] == EXPIRED:
                    if not self.life.check_money("%s: the expired invoice %s was never paid" % (name, inv[:8].hex())):
                        return None                    # a payment its payer has forgotten would show in the balances
                    self.rec.log("pay", "%s: its invoice %s was never sent and has expired: a new one" % (name, inv[:8].hex()))
                    refs = self.invoices()[name]
                    continue
            state = self.wait(lambda: self.settled(payer, inv, mine), "%s: %s pays %s %d, until the payer's journal has its end"
                              % (name, payer, payee, sat), local=True)
            self.rec.log("pay", "%s: %s in the payer's journal, payment %s" % (name, state, inv[:8].hex()), self.tip())
            if state == "done":
                return self.pay_done(name, ("host_paid", payee, sat, inv[:8].hex()) if payer == "host" else ("paid", payer, payee, sat, inv[:8].hex()))
            entry = ["failed", payer, payee, sat, inv[:8].hex()]
            if entry not in self.rec.get("book", []):
                self.book.failed(*entry[1:])
                self.keep(book=self.rec.get("book", []) + [entry])
            refs = self.invoices()[name]
            if lost:
                return self.pay_done(name, None)
        raise Refused("PAYMENT-FAILED", "%s: %d invoices failed back, one after the other; no money moved" % (name, TRIES))

    def left_by(self, name, payer, payee, sat, refs):
        """A payer that is gone may have sent this payment first, and only its own journal says so. The host's says what
        became of it: both balances moved (the ledger's entry), or neither (None)."""
        f, bal, cost = self.life, self.book.bal, self.book.cost(sat)
        by = self.tip() + RD.invoice_c(self.depth(payee)) + 3 * RD.A

        def look():
            dump = f.dump(f.host)
            held, now = [OC.own(dump, f.members[n].id, f.real) for n in (payer, payee)], OC.balances(dump)
            got = tuple(now.get(f.members[n].id) for n in (payer, payee))
            if None not in held and not any(x.pending for x in held):
                for what, want in (("made", (bal[payer] - cost, bal[payee] + sat)), ("never", (bal[payer], bal[payee]))):
                    if got == want:
                        return what
            self.must(self.tip() <= by, "PAYMENT-LEFT-PENDING", "%s left %s on its channel when it disappeared (the host's journal: %s); the "
                      "host's program claims it on the chain by itself, and this run is not good" % (payer, name, got))
            return None
        what = self.wait(look, "%s: what the host's journal says of the last payment of %s" % (name, payer), local=True)
        return ("paid", payer, payee, sat, bytes.fromhex(refs[-1])[:8].hex()) if what == "made" else None

    def too_late(self, name, payer, payee):
        """True when the end date is too close for this payment and the run goes on without it; refused unless it may."""
        end, tip = self.rec["E"], self.tip()
        last = RD.last_pay(end, self.depth(payer), self.depth(payee), payer == "host")
        self.must(tip <= last or self.args.skip_payments, "TOO-LATE-TO-PAY", "%s needs a height of %d at most, the tip is %d: the end date "
                  "comes first. The coins are safe; go on with --skip-payments to let the factory end" % (name, last, tip))
        if tip > last:
            self.rec.log("pay", "%s: not made, too close to the end date" % name, tip)
            self.keep(skipped=sorted(set(self.rec.get("skipped", [])) | {name}))
        return tip > last

    def new_invoice(self, name, payee, sat, refs):
        inv = self.life.invoice(payee, sat, expires=P.WEEK, timeout=PROGRAM_S)
        if inv is None:
            return None
        self.rec.point("%s:invoice-unsaved" % name)
        self.invoices(**{name: refs + [inv.hex()]})    # before it can be sent: from now on this invoice, and no other, is this payment
        self.rec.point("%s:invoice" % name)
        return inv

    def order_once(self, name, payer, payee, sat, inv):
        f = self.life

        def send():
            if self.state_of(payer, inv) is not None:
                return None, (202, "-"), None          # its journal has it after all
            if payer == "host":
                r, why = HP.host_send(f, payee, inv)
                return None, r, why
            code, *a = f.order(payer, inv, sat)
            return f._call(f.members[payer].proc, code, *a)
        self.local(send, lambda r: r[1] and not (r[1][0] == 409 and r[2] in P.WAIT), "%s: the channels ready" % name)
        _, r, why = self.answer
        self.rec.point("%s:sent" % name)
        return self.check(r[0] == 202 or why in ("already_paid", EXPIRED), "%s: %s sends %d sat to %s (%s, %s)" % (name, payer, sat, payee, r, why))

    def settled(self, payer, inv, mine):
        """done or failed; None while it is pending. Its expiry is a height: long past it, something is wrong, by name."""
        state = self.state_of(payer, inv)
        if state in ("done", "failed"):
            return state
        tip = self.tip()
        mine.setdefault("sent_at", tip)
        self.must(tip < mine["sent_at"] + int.from_bytes(inv[73:77], "big") + 3 * RD.A, "PAYMENT-STUCK",
                  "payment %s is still %s at height %d, sent at %d" % (inv[:8].hex(), state, tip, mine["sent_at"]))
        return None

    def pay_done(self, name, entry):
        """The ledger moved and compared with every program, then saved with the step's end."""
        book = [list(x) for x in self.rec.get("book", [])]
        if entry and list(entry) not in book:
            getattr(self.book, entry[0])(*entry[1:])
            book.append(list(entry))
            self.rec.point("%s:book-unsaved" % name)
            self.keep(book=book)
        self.life.check_money(name)

    # ---- 7. too late to pay

    def step_shut(self, _):
        f, end = self.life, self.rec["E"]
        pair = next(((a, b) for a, b in (("m2", "m3"), ("m3", "m2"), ("m1", "m2"), ("m1", "m3")) if not {a, b, "host"} & f.gone), None)
        if pair is None:
            self.rec.log("pay", "no two members are left to ask")
            return
        h = RD.last_pay(end, self.depth(pair[0]), self.depth(pair[1])) + 1
        self.to(h, "the first height at which %s may not pay %s any more" % pair)
        tip = self.tip()
        if tip >= end - 64:
            self.rec.log("pay", "not asked: at %d the host may already be publishing (from %d)" % (tip, end - 63), tip)
            return
        inv = f.invoice(pair[1], 100, expires=P.WEEK, timeout=PROGRAM_S)
        if inv:
            f.refuse(pair[0], inv, 100, RD.AFTER, "at the end date less %d, %s pays %s" % (end - tip, *pair))

    # ---- 8. the end

    def raws(self):
        return self.rec.get("last_raws", {})

    def tree_txids(self, t):
        """The tree's transactions: the funding's spender in the host's ending, and those the channels' outputs are in."""
        spots = {x[0] for x in self.book.funding.values()} if self.book else set()
        return spots | ({t["txid"]} if spots and [i["prev_txid"] for i in t["inputs"]] == [self.rec.get("funding_txid")] else set())

    def step_end(self, _):
        rec, f, end = self.rec, self.life, self.rec["E"]
        if "last_raws" not in rec.state["values"]:
            self.failed = []
            f.check_money("before the end: the states the host is to publish")
            if self.failed:
                return
            self.keep("states", last_raws=f.view().raw)
        if self.ending() == "gone":
            if "host" not in f.gone:
                self.stop("host", "the run's ending: the host is gone")
                f.gone.add("host")
                self.keep("host-gone", gone=sorted(f.gone))
                rec.log("host", "stopped for good: the members are left alone", self.tip())
            s = self.wait(self.factory_spender, "the end date, when each member's program sends the distribution", end)
            self.must(s not in {x[0] for x in self.book.funding.values()}, "UNKNOWN-SPEND", "%s opened the tree, and the host is gone" % s)
            self.keep(distribution=s)
            self.buried(s, BURIAL, "the distribution %s buried" % s)
            return
        latest = {n: L.CL.parse_tx(bytes.fromhex(x))["txid"] for n, x in self.raws().items()}
        self.wait(lambda: self.published(latest), "the host to publish every latest state, from height %d at the earliest" % (end - 63), end - 2)
        for n, txid in latest.items():
            self.buried(txid, BURIAL, "%s's latest state %s buried" % (n, txid))

    def factory_spender(self):
        s = self.chain.outspend(self.rec["funding_txid"], 0) or {}
        self.coins.look()
        return s["txid"] if s.get("spent") else None

    def published(self, latest):
        """Every channel's output is spent by the host's latest state. Any other spender ends the run, by name."""
        s = self.factory_spender()
        if self.tip() > self.rec["E"] and "late" not in self.said:
            self.said["late"] = True
            self.rec.log("host", "LATE: past the end date %d a latest state is in no block yet. The programs are left running, since they alone "
                         "can send it; the run will not be called good" % self.rec["E"], self.tip())
        if s is None:
            return False
        n = 0
        for m, at in self.book.funding.items():
            x = self.chain.outspend(*at) or {}
            if x.get("spent"):
                self.must(x["txid"] == latest[m], "OLD-STATE", "%s's channel was ended by %s, not by its latest state %s" % (m, x["txid"], latest[m]))
                n += 1
        if n == 0 and self.tip() >= self.rec["E"] and s not in {x[0] for x in self.book.funding.values()} and L.CL.parse_tx(
                bytes.fromhex(self.chain.raw(s)))["locktime"] == self.rec["E"]:
            raise Refused("HOST-LATE", "the host published nothing before the end date and the distribution %s paid the members: go on with "
                          "--gone host to count it" % s)
        return n == len(latest)

    # ---- 9. every wallet

    def due(self):
        """{member: what the end pays it}."""
        if not self.rec.get("distribution"):
            return {n: self.book.commitment(n)[0] for n in self.book.bal}
        t = L.CL.parse_tx(bytes.fromhex(self.chain.raw(self.rec["distribution"])))
        rest = self.sat.funding - L.ANCHOR_SAT - self.sat.distribution_fee
        share, more = divmod(rest, len(MEMBERS))
        outs = [(o["value"], o["script"]) for o in t["outputs"]]
        self.must(t["locktime"] == self.rec["E"] and sorted(v for v, s in outs if s != L.P2A) == sorted([share + more] + [share] * (len(MEMBERS) - 1)) and
                  sorted(s for _, s in outs) == sorted([L.P2A, *self.book.scripts.values()]), "WRONG-DISTRIBUTION",
                  "%s does not pay each member its third at the end date" % t["txid"])
        return {n: next(v for v, s in outs if s == script) for n, script in self.book.scripts.items()}

    def step_received(self, _):
        f, due = self.life, self.due()
        self.keep(due=due)
        for n, sat in due.items():
            if n in f.gone:
                self.rec.log(n, "gone: its %d sat are at a receive address of its own words, %s" % (sat, self.book.scripts[n]))
                continue
            self.stop(n, "its wallet is asked anew")
            self.start(n)
            by = self.tip() + 6

            def shown():
                if f.members[n].proc.count(r"wallet-coins count=\d+ total_sat=%d\b" % sat):
                    return True
                self.must(self.tip() <= by, "MEMBER-WALLET", "%s's own wallet does not show its %d sat" % (n, sat))
                return False
            if sat:
                self.wait(shown, "%s's own wallet to find its coin of %d sat" % (n, sat), local=True)
            self.check(True, "%s's own wallet, started again, shows %d sat" % (n, sat))

    # ---- 10. the sum

    def step_sum(self, _):
        """Two counts of the whole run, by outpoint and by group. It is good only if both come out to the satoshi."""
        rec = self.rec
        for txid in self.coins.look()[2]:
            self.buried(txid, BURIAL, "%s buried, for the sum" % txid[:16])
        coins, fees, txs = self.coins.look()
        bad, left = [], {at: c for at, c in coins.items() if not c.get("by")}
        due, by = self.due(), {}
        for c in left.values():
            by[c["who"]] = by.get(c["who"], 0) + c["sat"]
        bad += ["%s: %d sat in an output nobody named" % (at, c["sat"]) for at, c in left.items() if c["who"] in ("unnamed", "tree", "the factory") or c["who"].startswith("channel-")]
        # the fees, each transaction's own
        want = {rec["funding_txid"]: rec["fund_fee"]}
        if rec.get("distribution"):
            want[rec["distribution"]] = self.sat.distribution_fee
        else:
            want.update({x[0]: self.sat.tree_fee for x in self.book.funding.values()})
            want.update({L.CL.parse_tx(bytes.fromhex(raw))["txid"]: self.book.commitment(n)[2] for n, raw in self.raws().items()})
        burned = 0
        for txid, t in txs.items():
            if txid in want:
                if fees[txid] != want[txid]:
                    bad.append("the fee of %s is %d, not %d" % (txid, fees[txid], want[txid]))
            elif L.burns(t) and coins["%s:%d" % L.burns(t)]["who"] == "anchor":
                burned += 1
            else:
                bad.append("transaction %s is none the run names" % txid)
        bad += ["%s is on no server" % x for x in want if x not in txs]
        expect = {"change": rec["coin_sat"] - self.sat.funding - rec["fund_fee"], **{n: v for n, v in due.items() if v}}
        anchors = 1
        if not rec.get("distribution"):
            expect.update({"host-" + n: self.book.commitment(n)[1] for n in self.book.bal})
            anchors = S.TREE_TXS + len(MEMBERS)
        expect["anchor"] = (anchors - burned) * L.ANCHOR_SAT
        got = {k: v for k, v in by.items() if k != "data"}
        got.setdefault("anchor", 0)
        bad += ["%s holds %d, the payments say %d" % (k, got.get(k, 0), expect.get(k, 0)) for k in sorted(set(got) | set(expect)) if got.get(k, 0) != expect.get(k, 0)]
        total = sum(c["sat"] for c in left.values()) + sum(fees.values())
        self.coins.line("sum", "in %d = left %d + fees %d" % (rec["coin_sat"], total - sum(fees.values()), sum(fees.values())), total, "the run")
        bad += ["the coin was %d sat, the outputs and fees are %d" % (rec["coin_sat"], total)] if total != rec["coin_sat"] else []
        # the second count: tools/chain-ledger.py, no code of this driver, from every server at once
        scripts = {c["who"]: next(o["script"] for i, o in enumerate(txs[at.rsplit(":", 1)[0]]["outputs"]) if at.endswith(":%d" % i))
                   for at, c in left.items() if c["who"] not in ("anchor", "data")} if not bad else {}
        if scripts:
            a = ["--funding", str(rec["coin_sat"]), "--no-tree", "--follow", rec["funding_txid"] + ":0"]
            for who, script in sorted(scripts.items()):
                a += ["--group", "%s=%s" % (who, script)]
            for who, sat in sorted(expect.items()):
                a += ["--expect", "%s=%d" % (who, sat)]
            rc, out = self.drv.ledger(self.ctx, a + ["--expect", "fees=%d" % sum(fees.values()), "--expect", "in=%d" % rec["coin_sat"]], "pay")
            bad += [] if rc == 0 else ["tools/chain-ledger.py does not agree: %s" % out.strip()[-300:]]
        self.must(not bad, "SUM-DOES-NOT-COME-OUT", "this run is NOT good: %s" % "; ".join(bad[:6]))
        late = [] if rec.get("distribution") else ["%s's at %d" % (n, rec["blocks"][x][0]) for n, x in (
            (n, L.CL.parse_tx(bytes.fromhex(raw))["txid"]) for n, raw in self.raws().items()) if rec["blocks"][x][0] > rec["E"] - (RD.B - 1)]
        self.must(not late, "HOST-LATE", "every satoshi is named, but the host's states are in blocks too near the end date %d (%s): the run is not good"
                  % (rec["E"], ", ".join(late)))
        self.must(not rec.get("skipped"), "PAYMENTS-NOT-MADE", "every satoshi is named, but these were not made: %s" % ", ".join(rec.get("skipped") or []))
        self.keep(sum={"in": rec["coin_sat"], "fees": sum(fees.values()), **expect})
        rec.log("sum", "%d sat in = %s + fees %d, to the satoshi, by two counts" % (
            rec["coin_sat"], " + ".join("%s %d" % x for x in sorted(expect.items())), sum(fees.values())))


def options(ap):
    """The command line of this run, beside the driver's own."""
    g = ap.add_argument_group("--milestone pay (docs/runbooks/signet-payment-run.md)")
    g.add_argument("--wallets", default="", metavar="DIR", help="the four wallets' folders, host, m1, m2 and m3, made and their words "
                   "checked beforehand, each empty of coins")
    g.add_argument("--passphrase-file", default="", metavar="FILE", help="the file that holds those wallets' passphrase (closed to others); only "
                   "its name is ever given to a program")
    g.add_argument("--fund-sat", type=int, default=S.COIN_SAT, help="the host's coin (default %(default)s)")
    g.add_argument("--lifetime", type=int, default=S.LIFE, help="the factory's life in blocks (default %(default)s)")
    g.add_argument("--wind-down", type=int, default=36, help="its wind-down in blocks (default %(default)s)")
    g.add_argument("--cap-sat", type=int, default=CAP_MAX, help="the most a member may hold, as the build has it: %(default)s, and never more")
    g.add_argument("--fee-rate-asked", action="store_true", help="the owner asked for the --fee-rate given, if it is not 0.1")
    g.add_argument("--ending", choices=("stays", "gone"), default="stays", help="the host publishes every latest state, or it is stopped for "
                   "good before the end date and each member gets its third")
    g.add_argument("--gone", default="", metavar="NAME", help="resume without this party: its program or its folder never comes back")
    g.add_argument("--skip-payments", action="store_true", help="resume past payments for which the end date has come too close; the run "
                   "then ends, and is not called good")
    g.add_argument("--test-chain", default="", metavar="FILE", help="regtest: a chain somebody else keeps and mines: a JSON object, servers "
                   "[[URL, operator], ...], rpc and cookie")
    g.add_argument("--test-fault", action="append", default=[], metavar="WHAT@POINT", help="regtest: at POINT of the run, once: driver (killed, its "
                   "programs left), machine (all killed), or a party's name (its program killed)")


def faults(ctx, drv, run):
    """--test-fault: each fires once per run of the chain, noted on disk before it does."""
    path = os.path.join(ctx.private, "test-faults.json")
    fired = []
    if os.path.exists(path):
        with open(path) as f:
            fired = json.load(f)

    def on(point):
        for x in ctx.args.test_fault:
            what, at = x.split("@", 1)
            if at != point or x in fired:
                continue
            fired.append(x)
            with open(path, "w") as f:
                json.dump(fired, f)
            ctx.rec.log("driver", "test: %s is killed at %s" % (what, point))
            if what in PARTIES:
                p = run.life and run.life.party(what).proc
                if p:
                    p.p.kill()
                    p.p.wait()
                continue
            if what == "machine":
                for p in drv.STARTED:
                    p.p.kill()
            os.kill(os.getpid(), signal.SIGKILL)
    ctx.rec.hooks.append(on)


def run(ctx, drv):
    if ctx.args.passphrase_file:
        gzp_harness._PASS_FILE = os.path.abspath(ctx.args.passphrase_file)
    gzp_harness.OWN_GROUP = True                      # Ctrl-C reaches this driver alone, which stops the programs when it may

    def asked(signum, frame):
        for s in (signal.SIGTERM, signal.SIGINT):     # once: a second one never cuts Run.hold short
            signal.signal(s, signal.SIG_IGN)
        raise drv.Terminated()
    for s in (signal.SIGTERM, signal.SIGINT):
        signal.signal(s, asked)
    r = Run(ctx, drv)
    if ctx.args.test_fault:
        faults(ctx, drv, r)
    r.go()
