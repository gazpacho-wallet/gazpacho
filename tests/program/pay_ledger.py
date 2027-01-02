"""The expected ledger of a payment run, kept by the test from the payments alone.

Test side only, standard library only. Used by solo_payments_regtest.py (the run
on a real factory) and its rehearsal, tested by pay_ledger_test.py. It asks no
program what an amount should be: it is told what the test ordered, takes the
host's fee from the terms the test wrote, and works out

  - what each member holds, and what the host has given and earned;
  - what each channel's two latest commitments, the host's and the member's own, must pay, output by output, under
    which terms, and by keys of whom: the words the test made say that (pay_wallet.Words), never a program's first view;
  - what each channel output must become on the chain at the end.

problems() compares that with what the programs say (a View), as sentences: none
means everything agrees to the satoshi. The chain's side is counted by
tools/chain-ledger.py, which refuses an output in no named group; chain_forced()
gives it the groups and their totals, chain_end() holds each transaction's fee and
every burned anchor to what this run may do. sent_problems() does the same for
what a program said it broadcast.
"""
import importlib.util
import json
import os
import re

ANCHOR_SAT, DUST = 240, 330
P2A = "51024e73"
COMMIT_VB = {1: 124, 2: 167}     # a commitment with one or two outputs beside its anchor (terms.md 4.2)
OWN_VB = {1: 154, 2: 197}        # a member's own: its anchor is a P2TR output of DUST, 30 vB more than P2A (channel.md 4.2)
DELAY, PENALTY_RATE = 144, 10000  # both sides' to_self_delay and the claim delay (channel.md CH-15, term 44); 10.3a's rung
CHILD_OUT = [{"value": 0, "script": "6a03000000"}]     # an anchor-only child's one output: its whole input is fee

_spec = importlib.util.spec_from_file_location(
    "chain_ledger", os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "chain-ledger.py"))
CL = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(CL)


class Twice(Exception):
    """The test itself recorded one payment twice."""


def flip(txid):
    return bytes.fromhex(txid)[::-1].hex()


class Unnamed(Exception):
    """A broadcast line in a form this reader does not know: what was sent cannot be said."""


def broadcasts(lines):
    """Every transaction a program said it broadcast, parsed, in order: one line for a single transaction, one for a
    package, the parent's bytes and then the child's (program/executor.c, program/lwatch.c)."""
    out = []
    for line in lines:
        if "test-broadcast-" not in line:
            continue
        m = re.search(r"test-broadcast-(raw|package) len=(\d+) (?:parent_len=(\d+) )?hex=((?:[0-9a-f]{2})+)$", line)
        if m is None or len(m.group(4)) != 2 * int(m.group(2)) or (m.group(1) == "package") != (m.group(3) is not None):
            raise Unnamed(line[:120])
        raw, cut = bytes.fromhex(m.group(4)), int(m.group(3) or 0)
        try:
            out += [CL.parse_tx(x) for x in ((raw[:cut], raw[cut:]) if m.group(3) else (raw,))]
        except CL.Malformed as e:
            raise Unnamed("%s: %s" % (e, line[:120]))
    return out


def burns(t):
    """The (txid, vout) an anchor-only child spends, or None when t is anything else: it has that one input, so no other
    coin can pay its fee, and one empty output, so it pays nobody."""
    return (t["inputs"][0]["prev_txid"], t["inputs"][0]["prev_vout"]) if len(t["inputs"]) == 1 and t["version"] == 3 and \
        t["outputs"] == CHILD_OUT else None


def sent_problems(sent, must, may=()):
    """What is wrong with the transactions a program sent: every txid of `must` is there, and nothing else is but those
    of `may` and anchor-only children of either."""
    txids = {t["txid"] for t in sent}
    anchors = {(t["txid"], i) for t in sent for i, o in enumerate(t["outputs"])
               if t["txid"] in set(must) | set(may) and (o["value"], o["script"]) == (ANCHOR_SAT, P2A)}
    return ["it never sent %s" % x for x in must if x not in txids] + \
           ["it sent %s, which the run does not name" % t["txid"] for t in sent
            if t["txid"] not in must and t["txid"] not in may and burns(t) not in anchors]


class View:
    """What the programs say after a step. Each is {member: ...}; a value a stopped program cannot give is None,
    and is accepted only for a party named in `gone`.

    live, journal   (the member's end, the host's end) of the member's balance
    txids           ((host's own, member's other), (member's own, host's other)): the two commitments, by txid
    raw             the host's latest own commitment, as it logged it (hex)
    own             (the member's own commitment, the host's), each rebuilt from that party's journal (own_commit.Own)
    paid            {party: {payment hash prefix: state}}: the payments each party's journal says it made
    gone            the parties whose program the test stopped for good"""

    def __init__(self, live, journal, txids, raw, own, paid, gone=()):
        self.live, self.journal, self.txids, self.raw, self.own, self.paid, self.gone = live, journal, txids, raw, own, paid, set(gone)


class Book:
    def __init__(self, members, capacity, fee_base_msat, fee_ppm, words, rate=100, cap=10000):
        """capacity: the channel output's satoshis; the fees and the rate (sat per 1,000 vB): the terms the test wrote;
        words: a pay_wallet.Words, whose keys each party's are."""
        self.capacity, self.base, self.ppm, self.rate, self.cap = capacity, fee_base_msat, fee_ppm, rate, cap
        self.bal = {n: 0 for n in members}
        self.given = self.earned = 0
        self.entries = []                 # (hash prefix, payer, payee, sat, fee, "done" or "failed")
        self.scripts = {}                 # {member: its payout script}, when the test knows it
        self.funding = {}                 # {member: (txid, vout) of its channel output}, when the test knows it
        self.words = words
        self.keys = {}                    # {member: its channel's public keys}, as settled() found them by the words
        self.terms = {"funding_amount": capacity, "payout_reserve": (rate * 125 + 999) // 1000 + ANCHOR_SAT, "W": DELAY,
                      "W_host": DELAY, "commit_feerate": rate, "penalty_rate": PENALTY_RATE, "claim_delay": DELAY}

    # ---- the payments ----------------------------------------------------

    def fee_msat(self, sat):
        return self.base + sat * 1000 * self.ppm // 1000000

    def cost(self, sat):
        """What a member's payment of `sat` takes from it: the fee is rounded up to the satoshi (payment.md PM-OP-5)."""
        return sat + (self.fee_msat(sat) + 999) // 1000

    def just_over(self, balance):
        """The least amount whose cost is above `balance`."""
        a = max(1, balance - (self.cost(balance) - balance) - 2)
        while self.cost(a) <= balance:
            a += 1
        return a

    def _entry(self, ref, payer, payee, sat, fee, state):
        if any(e[0] == ref and e[5] == "done" for e in self.entries):
            raise Twice("payment %s is already in the ledger" % ref)
        self.entries.append((ref, payer, payee, sat, fee, state))

    def host_paid(self, payee, sat, ref):
        self._entry(ref, "host", payee, sat, 0, "done")
        self.bal[payee] += sat
        self.given += sat

    def paid(self, payer, payee, sat, ref):
        cost = self.cost(sat)
        self._entry(ref, payer, payee, sat, cost - sat, "done")
        self.bal[payer] -= cost
        self.bal[payee] += sat
        self.earned += cost - sat

    def failed(self, payer, payee, sat, ref):
        """Sent and failed back: nothing moves, and the payer's journal says so."""
        self._entry(ref, payer, payee, sat, 0, "failed")

    # ---- what a channel must look like -----------------------------------

    def commitment(self, n):
        """(member's output, host's output, fee) of n's channel with nothing pending."""
        b = self.bal[n]
        out = max(b, DUST) if b else 0
        fee = (self.rate * COMMIT_VB[2 if b else 1] + 999) // 1000
        return out, self.capacity - ANCHOR_SAT - fee - out, fee

    def own_commitment(self, n):
        """(member's output, host's output, fee) of the member's own commitment: its anchor is DUST."""
        b = self.bal[n]
        out = max(b, DUST) if b else 0
        fee = (self.rate * OWN_VB[2 if b else 1] + 999) // 1000
        return out, self.capacity - DUST - fee - out, fee

    def settled(self, v):
        """A view without problems: its keys, each already one the words give, may not change for another that is."""
        self.keys = self.keys or {n: own[0].keys for n, own in v.own.items()}

    def _source_problems(self, n, who, o):
        """What in a commitment is not by the words or the terms the test made: nothing here was ever a program's."""
        out = ["%s's channel: %s own commitment holds what no words of the run give: %s" % (n, who, x)
               for x in self.words.strangers(n, o, self.capacity)]
        out += ["%s's channel: %s own commitment has %s %d, the terms %d" % (n, who, k, o.terms[k], v)
                for k, v in self.terms.items() if o.terms[k] != v]
        if n in self.funding and (flip(o.outpoint[0].hex()), o.outpoint[1]) != self.funding[n]:
            out.append("%s's channel: %s own commitment is of another output" % (n, who))
        return out

    def _own_problems(self, n, own, raw, named):
        """The member's own commitment, which it has if it must leave alone: named is its txid in the running programs."""
        mine, host = own or (None, None)
        if mine is None or host is None:
            return ["%s's channel: no commitment in the journal of %s" % (n, n if mine is None else "the host")]
        both = (("the member's", mine), ("the host's", host))
        out = [x for who, o in both for x in self._source_problems(n, who, o)]
        pending = ["%s's channel: a payment is pending on %s own commitment" % (n, who) for who, o in both if o.pending]
        if pending:
            return out + pending
        if named is not None and named not in (mine.txid, flip(mine.txid)):
            out.append("%s's channel: the member's own commitment in its journal is not the one it names" % n)
        if raw and CL.parse_tx(bytes.fromhex(raw))["txid"] != host.txid:
            out.append("%s's channel: the host's commitment built from its journal is not the one it logged" % n)
        if mine.keys != host.keys or mine.keys != self.keys.get(n, mine.keys):
            out.append("%s's channel: its keys changed, or the two ends hold different ones" % n)
        t = CL.parse_tx(bytes.fromhex(mine.hex))
        spends = [[(i["prev_txid"], i["prev_vout"]) for i in x["inputs"]] for x in (t, CL.parse_tx(bytes.fromhex(raw)) if raw else t)]
        if spends[0] != spends[1]:
            out.append("%s's channel: the two commitments do not spend the same output" % n)
        member, rest, _ = self.own_commitment(n)
        if [o["value"] for o in t["outputs"]] != [v for v in (member, rest, DUST) if v]:
            out.append("%s's channel: the member's own commitment pays %s, ledger %d to the member and %d to the host"
                       % (n, [o["value"] for o in t["outputs"]], member, rest))
        return out

    def _commit_problems(self, n, raw, host_own):
        try:
            t = CL.parse_tx(bytes.fromhex(raw))
        except (CL.Malformed, ValueError) as e:
            return ["%s's channel: the host's commitment does not parse (%s)" % (n, e)]
        out = []
        if host_own is not None and host_own not in (t["txid"], flip(t["txid"])):
            out.append("%s's channel: the host's latest commitment on file is not the one it logged" % n)
        if n in self.funding and [(i["prev_txid"], i["prev_vout"]) for i in t["inputs"]] != [self.funding[n]]:
            out.append("%s's channel: the host's commitment does not spend its channel output alone" % n)
        if (t["version"], t["locktime"], [i["sequence"] for i in t["inputs"]]) != (3, 0, [1]):
            out.append("%s's channel: the host's commitment has version %d, lock time %d, sequences %s, not 3, 0 and 1"
                       % (n, t["version"], t["locktime"], [i["sequence"] for i in t["inputs"]]))
        member, host, _ = self.commitment(n)
        anchors = [o for o in t["outputs"] if o["script"] == P2A]
        rest = [o for o in t["outputs"] if o["script"] != P2A]
        if [o["value"] for o in anchors] != [ANCHOR_SAT]:
            out.append("%s's channel: the host's commitment has anchors %s" % (n, [o["value"] for o in anchors]))
        if sorted(o["value"] for o in rest) != sorted(v for v in (member, host) if v):
            out.append("%s's channel: the host's commitment pays %s, ledger %d to the member and %d to the host"
                       % (n, [o["value"] for o in rest], member, host))
        elif member and n in self.scripts and [o["value"] for o in rest if o["script"] == self.scripts[n]] != [member]:
            out.append("%s's channel: the member's output does not pay its payout script" % n)
        return out

    def host_script(self, n, raw):
        """The script of the host's own output on its commitment: the one that is neither the anchor nor the member's."""
        s = [o["script"] for o in CL.parse_tx(bytes.fromhex(raw))["outputs"] if o["script"] not in (P2A, self.scripts.get(n))]
        return s[0] if len(s) == 1 else None

    # ---- the comparison --------------------------------------------------

    def problems(self, v):
        out = []
        out += ["%s's payout script is none its words give" % n for n, s in sorted(self.scripts.items()) if not self.words.payout(n, s)]
        at = {n: self.words.indexes(n, own[1].keys)["host"][0] for n, own in v.own.items() if own and own[1]}
        if len(set(at.values())) != len(at):
            out.append("two channels have the host's keys of one index (%s)" % at)
        for n, b in sorted(self.bal.items()):
            want = (b, b)
            for what, got in (("running ends", v.live.get(n)), ("journals", v.journal.get(n))):
                if got is None:
                    out.append("%s's channel: no %s" % (n, what))
                    continue
                for who, g in zip((n, "host"), got):
                    if g is None and who in v.gone and what == "running ends":
                        continue
                    if g != b:
                        out.append("%s's channel: %s (member's, host's) %s, ledger %s" % (n, what, got, want))
                        break
            pairs = v.txids.get(n)
            for what, i in (("host's", 0), ("member's", 1)):
                a, c = pairs[i] if pairs else (None, None)
                if (a is None or c is None) and v.gone & {n, "host"}:
                    continue
                if not a or a != c:
                    out.append("%s's channel: the two ends name different %s commitments (%s, %s)" % (n, what, a, c))
            if not v.raw.get(n):
                out.append("%s's channel: the host logged no commitment" % n)
            else:
                out += self._commit_problems(n, v.raw[n], pairs[0][0] if pairs else None)
            out += self._own_problems(n, v.own.get(n), v.raw.get(n), (pairs[1][0] or pairs[1][1]) if pairs else None)
            if not 0 <= b <= self.cap:
                out.append("%s holds %d, outside 0 to the cap %d" % (n, b, self.cap))
        if sum(self.bal.values()) != self.given - self.earned:
            out.append("the members hold %d, the host gave %d and earned %d" % (sum(self.bal.values()), self.given, self.earned))
        for who in ["host"] + sorted(self.bal):
            want, got = {}, v.paid.get(who)
            for ref, payer, _, _, _, st in self.entries:
                if payer == who:
                    want[ref] = st
            if got != want:
                out.append("%s's journal holds the payments %s, ledger %s" % (who, got, want))
        return out

    # ---- the end ---------------------------------------------------------

    def chain_forced(self, raws, tree_txs, tree_fee, burned=0):
        """(groups, expected totals) for chain-ledger when the host's latest commitments end every channel: each
        member's balance to its payout script, each host output by itself, the anchors, the fees. burned: how many of
        the anchors a child of their own transaction turned into fees."""
        groups, expect, fees = [], [], tree_txs * tree_fee
        for n in sorted(self.bal):
            member, host, fee = self.commitment(n)
            groups.append(("host-%s" % n, self.host_script(n, raws[n]) or "none"))
            expect.append(("host-%s" % n, host))
            if member:
                groups.append((n, self.scripts[n]))
                expect.append((n, member))
            fees += fee
        return groups, expect + [("anchor", (tree_txs + len(self.bal) - burned) * ANCHOR_SAT), ("fees", fees + burned * ANCHOR_SAT)]

    def chain_end(self, ledger, funding, raws, tree_txs, tree_fee):
        """The whole end of run 1 on the chain: (it is right, what is wrong). ledger(groups, expect) runs chain-ledger and
        returns (ok, its words, its report). A step that was a block late goes with a child that burns its anchor
        (core/exit/exit_hostrec.c), which no date of the run decides: so the burned anchors are counted first, each
        known by its one input and its empty output, and the totals must then be right to the satoshi."""
        ok, words, report = ledger(*self.chain_forced(raws, tree_txs, tree_fee))
        if report is None:
            return False, words
        fees = {funding: None, **{self.funding[n][0]: tree_fee for n in self.bal}}
        fees.update({CL.parse_tx(bytes.fromhex(raws[n]))["txid"]: self.commitment(n)[2] for n in self.bal})
        anchors = {"%s:%d" % (t["txid"], o["n"]) for t in report["transactions"] if fees.get(t["txid"])
                   for o in t["outputs"] if o["kind"] == "p2a" and o["value"] == ANCHOR_SAT}
        bad, burned = ["%s, by a transaction with a coin of somebody's in it" % x for x in report["anchors_taken"]], 0
        for t in report["transactions"]:
            if t["txid"] not in fees:
                child = [x["prev"] for x in t["inputs"]], [{k: o[k] for k in ("value", "script")} for o in t["outputs"]]
                if len(child[0]) == 1 and child[0][0] in anchors and child[1] == CHILD_OUT:
                    burned += 1
                else:
                    bad.append("transaction %s, with a fee of %d, is none the run names, and no anchor's own child" % (t["txid"], t["fee"]))
            elif fees[t["txid"]] not in (None, t["fee"]):
                bad.append("the fee of %s is %d, not %d" % (t["txid"], t["fee"], fees[t["txid"]]))
        if burned:                        # with none, the totals asked for are the ones just compared
            ok, words, _ = ledger(*self.chain_forced(raws, tree_txs, tree_fee, burned))
        return ok and not bad, "; ".join(bad + ([words] if words else []))


def report(text):
    """The report chain-ledger.py --json printed, or None when it printed none."""
    try:
        return json.JSONDecoder().raw_decode(text)[0]
    except ValueError:
        return None
