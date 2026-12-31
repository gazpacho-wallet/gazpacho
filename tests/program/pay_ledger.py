"""The expected ledger of a payment run, kept by the test from the payments alone.

Test side only, standard library only. Used by solo_payments_regtest.py (the run
on a real factory) and its rehearsal, tested by pay_ledger_test.py. It asks no
program what an amount should be: it is told what the test ordered, takes the
host's fee from the terms the test wrote, and works out

  - what each member holds, and what the host has given and earned;
  - what each channel's latest host commitment must pay, output by output;
  - what each channel output must become on the chain at the end.

problems() compares that with what the programs say (a View), as sentences: none
means everything agrees to the satoshi. The chain's side is counted by
tools/chain-ledger.py, which refuses an output in no named group; chain_forced()
gives it the groups and their totals.
"""
import importlib.util
import os

ANCHOR_SAT, DUST = 240, 330
P2A = "51024e73"
COMMIT_VB = {1: 124, 2: 167}     # a commitment with one or two outputs beside its anchor (terms.md 4.2)

_spec = importlib.util.spec_from_file_location(
    "chain_ledger", os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "chain-ledger.py"))
CL = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(CL)


class Twice(Exception):
    """The test itself recorded one payment twice."""


def flip(txid):
    return bytes.fromhex(txid)[::-1].hex()


class View:
    """What the programs say after a step. Each is {member: ...}; a value a stopped program cannot give is None,
    and is accepted only for a party named in `gone`.

    live, journal   (the member's end, the host's end) of the member's balance
    txids           ((host's own, member's other), (member's own, host's other)): the two commitments, by txid
    raw             the host's latest own commitment, as it logged it (hex)
    paid            {party: {payment hash prefix: state}}: the payments each party's journal says it made
    gone            the parties whose program the test stopped for good"""

    def __init__(self, live, journal, txids, raw, paid, gone=()):
        self.live, self.journal, self.txids, self.raw, self.paid, self.gone = live, journal, txids, raw, paid, set(gone)


class Book:
    def __init__(self, members, capacity, fee_base_msat, fee_ppm, rate=100, cap=10000):
        """capacity: the channel output's satoshis; the fees and the rate (sat per 1,000 vB): the terms the test wrote."""
        self.capacity, self.base, self.ppm, self.rate, self.cap = capacity, fee_base_msat, fee_ppm, rate, cap
        self.bal = {n: 0 for n in members}
        self.given = self.earned = 0
        self.entries = []                 # (hash prefix, payer, payee, sat, fee, "done" or "failed")
        self.scripts = {}                 # {member: its payout script}, when the test knows it
        self.funding = {}                 # {member: (txid, vout) of its channel output}, when the test knows it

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

    def chain_forced(self, raws, tree_txs, tree_fee):
        """(groups, expected totals) for chain-ledger when the host's latest commitments end every channel: each
        member's balance to its payout script, each host output by itself, the anchors, the fees."""
        groups, expect, fees = [], [], tree_txs * tree_fee
        for n in sorted(self.bal):
            member, host, fee = self.commitment(n)
            groups.append(("host-%s" % n, self.host_script(n, raws[n]) or "none"))
            expect.append(("host-%s" % n, host))
            if member:
                groups.append((n, self.scripts[n]))
                expect.append((n, member))
            fees += fee
        return groups, expect + [("anchor", (tree_txs + len(self.bal)) * ANCHOR_SAT), ("fees", fees)]
