"""The payments of the stage 1 run, one step at a time, over any factory of payments_harness.py's kind.

Test side only. solo_payments_regtest.py runs them on a real factory; its rehearsal
(solo_payments_rehearsal.py) runs the same steps over the stand-in, so that the
steps themselves are known to work. After every step check_money compares the
expected ledger (pay_ledger.Book) with both ends of every channel, the two ends'
commitments, the host's signed commitment, the member's own as its journal holds
it (own_commit.py), every journal and every payment on record, and everyone()
says that every program that should run does. Whose the keys are is asked of the
words the test made (pay_wallet.Words), from the first comparison on.
"""
import struct
import time

import composite as C
import hostpay as HP
import own_commit as OC
import payments_harness as H
import pay_ledger as L
from gzp_harness import cmd, peer_id

WAIT = ("host_offline", "not_live")   # what a call answers while a channel is being taken up again: nothing is saved by it
F_TEMPORARY = 0x1007                  # GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE
KINDS = {"add": 1034, "fulfill": 1036, "revoke": 1046}
WEEK = 604800

# The run's payments (plan 2.2). m2's first balance is dust, 200 sat: its commitments then pay it 330 (channel.md 4.2).
# After that the three members never go below 2,300, and m1 ends exactly at the cap of 10,000.
DUSTY = ("m2", 200)
FIRST = (("m1", 6000), ("m2", 4800), ("m3", 4000))
TINY = 21
PLAIN = (("m1", "m2", 2300), ("m2", "m3", 2500), ("m3", "m1", 3000), ("m1", "m2", TINY))
# (payer, payee, sat, who is killed, once which of its messages has gone, where that is)
KILLED = (("m1", "m2", 2400, "m1", "add", "the payer, after its update_add_htlc went and before it signed it"),
          ("m2", "m3", 2600, "host", "revoke", "the host, with the payer's payment taken and before it offers the payee's"),
          ("m3", "m1", 2350, "m1", "fulfill", "the payee, after its update_fulfill_htlc went"))
LAST = ("m2", "m3", 2300)
ROOM, SPARE = 200, 300    # a member with less room than ROOM below the cap pays SPARE before the dates: each then asks for 100, and m1 is paid twice


class Steps(H.Factory):
    """What a factory needs beyond H.Factory: set_up() once its members' channels are known."""

    real = True          # False over the stand-in, whose members' signers have no cap
    tiny, least = TINY, 1     # the stand-in takes no payment below 100 sat; a factory whose terms set no least takes 1

    def set_up(self, book):
        self.book, self.gone, self.hosts, self.probe = book, set(), [self.host.proc], None
        HP.check = self.check
        self.check(self.hkey == book.words.host_key(), "the host's key, which the terms name, is the one its words give")

    def identify(self):
        """Each channel's output, as the host's first commitment names it, and by it the channel's id (the calls and the
        journals take it) and its name in the lines. Every later commitment is held to that output."""
        for n, m in self.members.items():
            end, raw = time.time() + 60, self.raw(n)
            while raw is None and time.time() < end:       # it is said a moment after the channel is open
                time.sleep(0.2)
                raw = self.raw(n)
            if raw is None:
                self.check(False, "the host signed no commitment of %s's channel that it said within a minute" % n)
                continue
            t = L.CL.parse_tx(bytes.fromhex(raw))
            at = self.book.funding[n] = (t["inputs"][0]["prev_txid"], t["inputs"][0]["prev_vout"])
            m.id = OC.channel_id(*at)
            self.check(m.chan == OC.name(*at, self.real), "%s's channel is named by its own output (%s)" % (n, m.chan))

    # ---- the programs ----------------------------------------------------

    def block(self):
        """One more block, seen by every program (nothing without a chain)."""

    def forget(self, proc):
        """`proc` ended as the test meant it to: nothing waits for it."""

    def party(self, name):
        return self.host if name == "host" else self.members[name]

    def up(self, name):
        return self.party(name).proc.p.poll() is None

    def everyone(self, step):
        """Every program that should run does: a clock or a wait passes over one that ended with status 0."""
        dead = [p.name for p in self.parties() if p.name not in self.gone and not self.up(p.name)]
        return self.check(not dead, "%s: every program that should run does%s" % (step, " (ended: %s)" % dead if dead else ""))

    def unlocked(self, step):
        """No program that should run has locked its wallet. One that did answers no command and says nothing of its channel,
        with no error and its process alive: said by name here, or the run would report a wrong channel instead."""
        shut = []
        for p in self.parties():
            if p.name in self.gone or p.proc is None:
                continue
            with p.proc.cv:
                said = [x for x in p.proc.lines if "idle-lock start" in x or "idle-lock dropped" in x]
            if said and "dropped" in said[-1]:
                shut.append("%s's wallet is locked (%s)" % (p.name, said[-1].split("how=")[1].split()[0]))
        return not shut or self.check(False, "%s: %s: nobody used it for as long as its idle lock waits; it takes part in nothing "
                                             "until it is unlocked, so nothing of its channel is compared" % (step, ", ".join(shut)))

    def again(self, name, extra=()):
        """A program that has ended, started again on its folder; every channel resumed, every member connected."""
        party = self.party(name)
        marks = {} if name != "host" else {n: 0 for n in self.members}
        since = {n: self.connects(n) for n in marks}
        self.start(party, extra)
        if name == "host":
            self.hosts.append(party.proc)
        chans = [m.chan for m in self.members.values()] if name == "host" else [party.chan]
        ok = all(party.proc.wait_for(r"chan-resumed channel=%s " % c, timeout=60) is not None for c in chans)
        end = time.time() + 60
        while time.time() < end and any(self.up(n) and self.connects(n) <= since[n] for n in marks):
            time.sleep(0.2)
        ok = ok and all(not self.up(n) or self.connects(n) > since[n] for n in marks)
        self.check(ok, "%s is started again%s and takes up its channels" % (name, " with %s" % " ".join(extra) if extra else ""))

    def connects(self, n):
        return self.members[n].proc.count(r"connected peer=%s" % peer_id(self.hkey))

    def linked(self, timeout=60):
        """Until both ends of every channel take payments again, asked with an invoice already paid: the host answers
        already_paid, a member anything but WAIT. Nothing is saved by either."""
        end, left = time.time() + timeout, [n for n in self.members if n not in self.gone]
        while left and time.time() < end:
            _, said, mwhy = self._call(self.members[left[0]].proc, C.PAY_CHECK, (12, self.probe), (14, H.u64(10000)))
            _, hwhy = HP.host_send(self, left[0], self.probe)
            if said is not None and mwhy not in WAIT and hwhy == "already_paid":
                left.pop(0)
            elif not self.unlocked("waiting for %s's channel" % left[0]):
                return
            else:
                time.sleep(0.3)
        self.check(not left, "every channel takes payments again on both ends (waiting: %s)" % left)

    # ---- the comparison --------------------------------------------------

    def raw(self, n):
        """The newest signed commitment of n's channel the host logged, over all its runs."""
        for p in reversed(self.hosts):
            with p.cv:
                for line in reversed(p.lines):
                    if "chan-own-raw channel=%s " % self.members[n].chan in line:
                        return line.rsplit("hex=", 1)[1]
        return None

    def view(self):
        live, txids = {}, {}
        for n, m in self.members.items():
            a = self.status(m.proc, m.id) if self.up(n) else {}
            b = self.status(self.host.proc, m.id) if self.up("host") else {}
            live[n] = tuple(int(s["member_balance"]) if "member_balance" in s else None for s in (a, b))
            txids[n] = ((b.get("own_txid"), a.get("other_txid")), (a.get("own_txid"), b.get("other_txid")))
        dumps = {p.name: self.dump(p) or [] for p in self.parties()}
        said = {p.name: self.journal_money(p, dumps[p.name]) for p in self.parties()}
        own = {n: tuple(OC.own(dumps[w], m.id, self.real) for w in (n, "host")) for n, m in self.members.items()}
        held = {w: OC.balances(d) for w, d in dumps.items()}
        journal = {n: tuple(held[w].get(m.id) for w in (n, "host")) for n, m in self.members.items()}
        return L.View(live, journal, txids, {n: self.raw(n) for n in self.members}, own,
                      {w: s[1] for w, s in said.items()}, self.gone)

    def check_money(self, step):
        self.everyone(step)
        end = time.time() + 90
        while True:
            v = self.view()
            if not self.unlocked(step):
                return False
            bad = self.book.problems(v)
            if not bad or time.time() > end:
                break
            time.sleep(0.3)
        for b in bad:
            self.check(False, "%s: %s" % (step, b))
        if not bad:
            self.book.settled(v)
        self.everyone(step)
        return self.check(not bad, "%s: both ends of every channel, both commitments of each, the journals and the payments on "
                          "record are the ledger's %s, the host gave %d and earned %d"
                          % (step, self.book.bal, self.book.given, self.book.earned))

    # ---- calls -----------------------------------------------------------

    def invoice(self, payee, sat, expires=3600, refused=None, timeout=60):
        """The payee's invoice, decoded, or None. refused: it must be refused, with this reason."""
        end = time.time() + timeout
        while True:
            p = self.members[payee].proc
            at, r, why = self._call(p, C.PAY_INVOICE, (12, H.u64(sat)), (14, H.u64(expires)))
            self.said = (r[0] if r else None, why)
            if why not in WAIT or time.time() > end:
                break
            time.sleep(0.5)
        if r is None and not self.unlocked("%s is asked for an invoice of %d" % (payee, sat)):
            return None
        if refused:
            self.check(self.said == (409, refused), "%s issues no invoice of %d: %s %s" % ((payee, sat) + self.said))
            return None
        dec = p.wait_for(r"pay-test-invoice decoded=([0-9a-f]{342})", start=at, timeout=30) if self.said[0] == 201 else None
        if not self.check(dec is not None, "%s issues an invoice of %d, and the test can read it %s" % (payee, sat, self.said)):
            return None
        inv = bytes.fromhex(dec.group(1))
        amount, fees = struct.unpack(">Q", inv[65:73])[0], struct.unpack(">II", inv[159:167])
        self.check(amount == sat * 1000 and fees == (self.book.base, self.book.ppm),
                   "it asks %d msat (%d) and the terms' fee %s (%s)" % (sat * 1000, amount, (self.book.base, self.book.ppm), fees))
        self.check(self.book.words.node(payee, inv[85:118].hex()) and inv[118:151].hex() == self.hkey,
                   "it is to be paid to a node key of %s's own words, by way of the host" % payee)
        return inv

    def order(self, payer, inv, sat):
        """The person's confirmation: this amount, and not a satoshi more than the terms' fee on it."""
        return (C.PAY_SEND, (12, inv), (14, H.u64(self.book.fee_msat(sat))), (16, H.u64(sat)), (18, H.u64(self.book.cost(sat))))

    def ended(self, payer, inv, timeout=60):
        """The payment's state in the payer's journal once it is not pending any more."""
        end, state = time.time() + timeout, None
        while time.time() < end:
            _, pays = self.journal_money(self.party(payer))
            state = (pays or {}).get(inv[:8].hex())
            if state not in (None, "pending"):
                break
            time.sleep(0.3)
        return state

    def signed_numbers(self, n):
        """(own, other): the numbers of the newest commitments of n's channel in the host's journal, its own and the one it
        signed for n; None when the journal does not say. An offer to n is a commitment signed for it, saved before it goes."""
        s = OC.newest(self.dump(self.host), self.members[n].id)
        return s and (s.own_n, s.other_n)

    # ---- steps -----------------------------------------------------------

    def host_pay(self, payee, sat, block=True):
        step = "the host pays %s %d" % (payee, sat)
        if block:
            self.block()
        inv = self.invoice(payee, sat)
        if inv is None:
            return None
        r, why = HP.host_send(self, payee, inv)
        if not self.check(r is not None and r[0] == 202, "%s: sent (%s, %s)" % (step, r, why)):
            return None
        state = self.ended("host", inv)
        self.check(state == "done", "%s: done in the host's journal (%s)" % (step, state))
        if state != "done":
            return None
        self.book.host_paid(payee, sat, inv[:8].hex())
        self.probe = self.probe or inv
        self.check_money(step)
        return inv

    def pay(self, payer, payee, sat, kill=None, block=True):
        """One payment, a block mined first unless told not to. kill: (who, its message, where), killed once and started
        again in the middle."""
        step = "%s pays %s %d%s" % (payer, payee, sat, ", killed: %s" % kill[2] if kill else "")
        if block:
            self.block()
        if kill:
            self.stop(self.party(kill[0]))
            self.forget(self.party(kill[0]).proc)
            self.again(kill[0], ("--test-kill-after-send", "%s:1" % kill[1]))
            self.linked()
        inv = self.invoice(payee, sat)
        if inv is None:
            return False
        cut = kill and kill[:2] == ("host", "revoke")
        before = self.signed_numbers(payee) if cut else None
        code, *args = self.order(payer, inv, sat)
        if kill and kill[0] == payer:
            self.members[payer].proc.send(cmd(code, *args))     # it may end before it answers
        else:
            _, r, why = self._call(self.members[payer].proc, code, *args)
            if not self.check(r is not None and r[0] == 202, "%s: sent (%s, %s)" % (step, r, why)):
                return False
        if kill:
            self.killed(step, kill)
        state = self.ended(payer, inv)
        if cut and state == "failed" and self.fail_codes.get(inv[:8].hex()) == F_TEMPORARY:
            # D-ledg1-1: the host, started again before it has the payee back, offers it nothing and returns the payment
            # (payment.md PM-10 step 3). Taken in this one place, and only as that: a payment offered and then refused comes
            # back with the same code (D-ledg2-1). Nothing may have moved, and asked anew it must be done.
            now = self.signed_numbers(payee)
            if self.check(now is not None and now == before, "%s: returned, temporary_channel_failure, not yet offered: the host signed "
                          "nothing on %s's channel since before it was sent (numbers %s, then %s)" % (step, payee, before, now)):
                self.book.failed(payer, payee, sat, inv[:8].hex())
                return self.check_money("%s: returned, temporary_channel_failure" % step) and self.pay(payer, payee, sat)
        self.check(state == "done", "%s: done in the payer's journal (%s)" % (step, state))
        if state == "done":
            self.book.paid(payer, payee, sat, inv[:8].hex())
        elif state == "failed":
            self.book.failed(payer, payee, sat, inv[:8].hex())   # failed cleanly: the money is still checked
        self.check_money(step)
        return state == "done"

    def killed(self, step, kill):
        p = self.party(kill[0]).proc
        self.check(p.wait_for(r"test-kill after-send kind=%d m=1 " % KINDS[kill[1]], timeout=60) is not None,
                   "%s: it passes its kill point" % step)
        code = p.exit_code(30)
        self.check(code == 70, "%s: it is gone (exit %s)" % (step, code))
        self.forget(p)
        self.check(all(self.up(x.name) for x in self.parties() if x.name != kill[0]), "%s: the others run on" % step)
        self.again(kill[0])
        self.linked()
        self.block()                                       # a released payment may wait for a tip (#435)

    def restart_all(self):
        """All four killed (SIGKILL) and started again."""
        for p in self.parties():
            self.kill(p)
        for p in self.parties():
            self.again(p.name)
        self.linked()
        self.block()
        self.check_money("all four killed and started again")

    def refuse(self, payer, inv, sat, reason, what):
        """A member's payment refused before anything leaves; check_money finds a record of it, or a satoshi moved."""
        code, *args = self.order(payer, inv, sat)
        _, r, why = self._call(self.members[payer].proc, code, *args)
        self.check(r is not None and r[0] == 409 and why == reason, "%s: refused, 409 %s (%s, %s)" % (what, reason, r, why))
        self.check_money(what)

    def host_refuse(self, payee, inv, reason, what):
        r, why = HP.host_send(self, payee, inv)
        self.check(r is not None and r[0] == 409 and why == reason, "%s: refused, 409 %s (%s, %s)" % (what, reason, r, why))
        self.check_money(what)

    def make_room(self):
        """Before the last payments: a member the refusals left at the cap may ask for no invoice (above_receivable, and
        rightly), so it pays the member that holds least once."""
        for n in [n for n, b in self.book.bal.items() if self.book.cap - b < ROOM]:
            if not self.pay(n, min(self.book.bal, key=self.book.bal.get), SPARE):
                return False
        return True

    # ---- the table of plan 2.2 -------------------------------------------

    def first_balances(self):
        """False: no payment could be made at all."""
        for n, sat in (DUSTY,) + FIRST:
            if self.host_pay(n, sat) is None:
                return False
        self.host_refuse("m1", self.probe, "already_paid", "the host is told to pay m1's first invoice again")
        return True

    def payments(self):
        """Every payment, every kill, then all four restarted and one more. False: the steps after it mean nothing."""
        for a, b, sat in PLAIN:
            if not self.pay(a, b, self.tiny if sat == TINY else sat):
                return False
        for a, b, sat, who, what, where in KILLED:
            if not self.pay(a, b, sat, (who, what, where)):
                return False
        self.restart_all()
        return self.pay(*LAST)

    def refusals(self):
        bal, cap = self.book.bal, self.book.cap
        # over the balance: the least amount whose cost is over it
        sat = self.book.just_over(bal["m2"])
        self.check(self.book.cost(sat) - bal["m2"] == 1, "m2 holds %d; %d costs one satoshi more" % (bal["m2"], sat))
        inv = self.invoice("m3", sat)
        if inv:
            self.refuse("m2", inv, sat, "not_enough_balance", "one satoshi over m2's balance")
        # over the cap: at the payee, at the host that pays, and at the host that forwards
        room = cap - bal["m1"]
        if self.real:
            self.invoice("m1", room + 1, refused="above_receivable")
            self.check_money("m1 asked for an invoice one satoshi over the cap")
        inv = self.invoice("m1", room)
        if inv:
            over = HP.forged(inv, amount_msat=(room + 1) * 1000)
            self.host_refuse("m1", over, "above_receivable", "the host told to pay m1 one satoshi over the cap")
            if self.real:
                self.over_forwarded("m3", "m1", over, room + 1)
        # the control: exactly at the cap it is paid and forwarded, and the next least payment is not
        spare = self.invoice("m1", self.tiny)
        if spare and self.pay("m3", "m1", room):
            self.check(bal["m1"] == cap, "m1 holds exactly the cap, %d" % cap)
            over = HP.forged(spare, amount_msat=self.least * 1000)
            self.host_refuse("m1", over, "above_receivable", "the host told to pay m1 %d more, at the cap" % self.least)
            if self.real:
                self.over_forwarded("m3", "m1", over, self.least)

    def over_forwarded(self, payer, payee, inv, sat):
        step = "%s pays %s one satoshi over the cap" % (payer, payee)
        code, *args = self.order(payer, inv, sat)
        _, r, why = self._call(self.members[payer].proc, code, *args)
        self.check(r is not None and r[0] == 202, "%s: the payer cannot know, and sends it (%s, %s)" % (step, r, why))
        state = self.ended(payer, inv)
        got = self.fail_codes.get(inv[:8].hex())
        self.check(state == "failed" and got == F_TEMPORARY, "%s: the host fails it back (%s, %s)" % (step, state, got))
        self.book.failed(payer, payee, sat, inv[:8].hex())
        self.check_money(step)
