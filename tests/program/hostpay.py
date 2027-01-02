#!/usr/bin/env python3
"""program_hostpay (payment.md 15a, HP-1 to HP-10): the host pays a member's
invoice, a host and three members, each its own process
(tests/program/payments_harness.py). Built on tentative owner decisions
(2026-12-07); to be compared with the owner's final answers.

Every channel opens at zero, as in a real factory: a member's first balance
is the host's own payment of an invoice the member made. After every step,
every channel's balance on both its ends equals the ledger to the satoshi,
and each party's journal (decoded with the engines' own structures) holds
the same; each host payment's end is in the host's journal.

  1. One factory, three members, every opening balance 0. Nobody can pay:
     a member's payment is refused (not_enough_balance).
  2. The host pays m1's invoice of 600 sat: 0 to 600 on both ends of m1's
     channel and in both journals; the other channels untouched; the host's
     journal holds the payment record (payment_out) as done.
  3. Refused with nothing saved (the host's journal gets no payment record,
     nothing moves): one satoshi above the cap, also for a member that
     already holds a balance or is at the cap (the members here run a
     stand-in signer with the cap lifted and issue such invoices: the
     host's own check holds); the invoice of another member; an expired
     invoice; a member's own process given the command (only the host's own
     command starts a host payment).
  4. The same invoice twice pays once (already_paid).
  5. The host killed right after its update_add_htlc has gone
     (--test-kill-after-send add:1): started again, the payment completes,
     once.
  6. The member killed right after its update_fulfill_htlc has gone
     (fulfill:1): started again, the payment completes, once.
  7. Two host payments at once (two members, then twice the same member).
  8. A host payment beside a member's payment through the host, sent at
     once: both complete; then payments member to member with the balances
     the host's payments gave.
  8b. A member pays from the invoice's signed string; its own 16 records
     used, one more is refused (records_full) with what to wait for.
  9. The host's 16 payment records used (GZ_PAY_MAX_OUTP): one more is
     refused (records_full) with nothing saved, and the first invoice paid
     is still already_paid, then and after a restart of the host (HP-7).
 10. Every process stops cleanly; no node-error line anywhere.

The regtest form (CI only; skipped without bitcoind, exit 77): the same,
every process on a regtest chain of the test's own.

Usage: hostpay.py <gazpacho-test> <workdir> [--regtest [BITCOIN_BIN_DIR]]"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import composite as C  # noqa: E402
import payments_harness as H  # noqa: E402
from gzp_harness import Checks, cmd  # noqa: E402

check = Checks()
HOSTPAY = 0x7e98          # CHP_CMD_HOSTPAY (core/node/chanpart.c), test builds only
RECORDS = 16              # GZ_PAY_MAX_OUTP (gazpacho/payment.h)
PAYMENT_OUT = 0x00060004  # the payer's payment record (P2; gazpacho/payment.h)
u64 = H.u64


def main():
    args = sys.argv[1:]
    exe, work = os.path.abspath(args[0]), os.path.abspath(args[1])
    rt = None
    if "--regtest" in args:
        i = args.index("--regtest")
        bindir = args[i + 1] if len(args) > i + 1 else os.environ.get("GZ_BITCOIN_BIN", "")
        if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
            print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN); the regtest form runs in CI")
            return 77
        os.makedirs(work, exist_ok=True)
        rt = H.Regtest(bindir, os.path.join(work, "chain"))
        work = os.path.join(work, "run")
    f = H.Factory(exe, work, check, [("m1", 0), ("m2", 0), ("m3", 0)], regtest=rt)
    try:
        run(f)
    finally:
        f.stop_all()
    return check.result("hostpay" + (" (regtest)" if rt else ""), f.logs)


def host_send(f, member, inv, proc=None):
    """The host's own command: pay `inv` over `member`'s channel. (result, refusal reason)."""
    m = f.members[member]
    # the whole id where the steps know it (pay_steps.identify): in a solo tree m.chan is a name for the lines, no id
    _, r, why = f._call(proc or f.host.proc, HOSTPAY, (12, bytes.fromhex(getattr(m, "id", m.chan))), (14, inv))
    return r, why


def signed_invoice(f, member, amount):
    """A new invoice of `member`: (its string, as a person is given it; its decoded form)."""
    p = f.members[member].proc
    im, inv = p.mark(), f.invoice(member, amount)
    s = p.wait_for(r"node-log pay-test-invoice signed=(ln[0-9a-z]+)", start=im, timeout=5)
    check(inv is not None and s is not None, "%s's invoice of %d sat, as signed" % (member, amount))
    return (s.group(1).encode() if s else b""), (inv or b"")


def changed(s, i):
    """The invoice string with character `i` of its data changed and its checksum made again (BIP 173), as whoever
    changes one does: only its signature is then wrong."""
    b32 = "qpzry9x8gf2tvdw0s3jn54khce6mua7l"
    s = s.decode()
    hrp, data = s[:s.rindex("1")], [b32.index(x) for x in s[s.rindex("1") + 1:-6]]
    data[i] ^= 1
    c = 1
    for v in [ord(x) >> 5 for x in hrp] + [0] + [ord(x) & 31 for x in hrp] + data + [0] * 6:
        top, c = c >> 25, (c & 0x1ffffff) << 5 ^ v
        for k, g in enumerate((0x3b6a57b2, 0x26508e6d, 0x1ea119fa, 0x3d4233dd, 0x2a1462b3)):
            c ^= g if top >> k & 1 else 0
    data += [(c ^ 1) >> 5 * (5 - k) & 31 for k in range(6)]
    return (hrp + "1" + "".join(b32[v] for v in data)).encode()


def by_string(f, p, code, *args):
    """A payment command given the invoice as signed (field 20): (result, refusal reason)."""
    _, r, why = f._call(p, code, *args)
    return r, why


def host_state(f, inv, want, timeout=30):
    """The payment's state in the host's journal, once it is `want` or the time is up."""
    end, state = time.time() + timeout, None
    while time.time() < end:
        _, pays = f.journal_money(f.host)
        state = (pays or {}).get(inv[:8].hex())
        if state == want:
            break
        time.sleep(0.3)
    return state


def host_records(f):
    """How many payment_out records the host's journal holds."""
    return H.pay_record_types(f.dump(f.host) or []).count(PAYMENT_OUT)


def credit(f, member, amount):
    """The ledger after a host payment: the member holds `amount` more, from the host's side."""
    f.ledger[member] += amount
    f.total += amount


def host_pay(f, member, amount, step):
    """The host pays a new invoice of `member`; the money and the journals are checked."""
    inv = f.invoice(member, amount)
    if not check(inv is not None, "%s: %s's invoice of %d sat" % (step, member, amount)):
        return None
    r, why = host_send(f, member, inv)
    check(r is not None and r[0] == 202, "%s: the host sends it (%s, %s)" % (step, r, why))
    state = host_state(f, inv, "done")
    check(state == "done", "%s: the host's journal holds the payment as done (%s)" % (step, state))
    credit(f, member, amount)
    f.check_money(step)
    return inv


def refused(f, member, inv, reason, step, proc=None, status=409):
    """A host payment refused: the reason, no payment record saved, nothing moves."""
    before = host_records(f)
    r, why = host_send(f, member, inv, proc)
    check(r is not None and r[0] == status and (reason is None or why == reason),
          "%s: refused, %d %s (%s, %s)" % (step, status, reason, r, why))
    check(host_records(f) == before, "%s: nothing saved: the host's journal still holds %d payment records (%d)"
          % (step, before, host_records(f)))
    f.check_money(step)


def above_cap(f, member, amount, step):
    """An invoice that would take `member` above the cap. These programs run their members with a stand-in
    signer whose cap is lifted (--test-pay-live), so the member issues it; the host's own check (HP-4) does not
    depend on that: refused, nothing saved."""
    inv = f.invoice(member, amount)
    if inv:
        refused(f, member, inv, "above_receivable", step)


def wait_linked(f, names, probe, timeout=30):
    """Until the host and each member named have re-established their channel (payments wait for
    channel_reestablish, channel.md 12.1): neither end answers host_offline any more. `probe` is a paid invoice:
    the member is asked whether it could pay it, the host to pay it again (already_paid; nothing is saved)."""
    end, left = time.time() + timeout, list(names)
    while left and time.time() < end:
        n = left[0]
        _, _, mwhy = f._call(f.members[n].proc, C.PAY_CHECK, (12, probe), (14, u64(10000)))
        _, hwhy = host_send(f, n, probe)
        if mwhy != "host_offline" and hwhy != "host_offline":
            left.pop(0)
        else:
            time.sleep(0.3)
    check(not left, "the channels of %s are re-established on both ends (%s still waiting)" % (", ".join(names), left))


def forged(inv, amount_msat=None, expires_at=None):
    """The decoded invoice with one field altered (inv_get's layout, core/node/chanpart.c)."""
    b = bytearray(inv)
    if amount_msat is not None:
        b[65:73] = u64(amount_msat)
    if expires_at is not None:
        b[77:85] = u64(expires_at)
    return bytes(b)


def restart_with(f, party, extra=()):
    """Stop `party` and start it again with `extra` switches; every channel resumed and connected."""
    marks = {n: m.proc.mark() for n, m in f.members.items() if m is not party}
    f.stop(party)
    p = f.start(party, extra)
    chans = [m.chan for m in f.members.values()] if party is f.host else [party.chan]
    ok = all(p.wait_for(r"node-log chan-resumed channel=%s " % c, timeout=30) is not None for c in chans)
    if party is f.host:
        ok = f.wait_reconnected(marks) and ok
    check(ok, "%s is started again%s and resumes" % (party.name, " with %s" % " ".join(extra) if extra else ""))


def run(f):
    # 1. the factory, every balance 0
    f.start(f.host)
    for m in f.members.values():
        f.start(m)
    if not f.open_channels():
        return
    f.check_money("opened at zero")
    inv = f.invoice("m2", 500)
    if inv:
        r, why = f.send("m1", inv, 500)
        check(r is not None and r[0] == 409 and why == "not_enough_balance",
              "at zero no member can pay: 409 not_enough_balance (%s, %s)" % (r, why))
    f.check_money("after the refused member payment")
    check(host_records(f) == 0, "the host's journal holds no payment record yet (%d)" % host_records(f))

    # 2. the host pays m1's invoice of 600 sat
    first = host_pay(f, "m1", 600, "host payment 1 (m1, 600 sat)")
    check(f.ledger == {"m1": 600, "m2": 0, "m3": 0}, "0 to 600 for m1, the others untouched (%s)" % f.ledger)
    check(host_records(f) >= 1, "the host's journal holds the payment record payment_out (%d)" % host_records(f))

    # 3. refused with nothing saved
    inv2 = f.invoice("m2", H.CAP)
    if inv2:
        refused(f, "m2", forged(inv2, amount_msat=(H.CAP + 1) * 1000), "above_receivable",
                "one satoshi above the cap (%d sat)" % (H.CAP + 1))
        refused(f, "m3", inv2, "not_live", "m2's invoice over m3's channel")
        refused(f, "m2", forged(inv2, expires_at=1), "expired", "an expired invoice")
        # Kills hostpay-glue-not-host
        refused(f, "m2", inv2, None, "a member's own process given the host's command", proc=f.members["m2"].proc)
    above_cap(f, "m1", H.CAP - 600 + 1, "m1 holds 600: one satoshi more than the cap leaves")

    # 3b. the invoice as a person has it: its signature is checked by the program itself (payment.md PM-4)
    s, dec = signed_invoice(f, "m1", 110)
    chan, limits = (12, bytes.fromhex(f.members["m1"].chan)), ((14, u64(10000)), (16, u64(110)), (18, u64(120)))
    bad = changed(s, 5)   # the time it was made, by 2 seconds: the expiry PM-4a rests on. Kills hostpay-glue-signature
    before = host_records(f)
    for what, p, code, args in (("the host's payment", f.host.proc, HOSTPAY, (chan,)),
                                ("a member's payment", f.members["m2"].proc, C.PAY_SEND, limits),
                                ("a member's question", f.members["m2"].proc, C.PAY_CHECK, limits[:1])):
        r, why = by_string(f, p, code, *args, (20, bad))
        check(r is not None and r[0] == 409 and why == "not_an_invoice",
              "%s of an invoice changed after it was signed: 409 not_an_invoice (%s, %s)" % (what, r, why))
    check(host_records(f) == before, "a changed invoice: nothing saved")
    r, why = by_string(f, f.host.proc, HOSTPAY, chan, (20, s))
    check(r is not None and r[0] == 202 and host_state(f, dec, "done") == "done",
          "the host pays m1's invoice from its string (%s, %s)" % (r, why))
    credit(f, "m1", 110)
    f.check_money("host payment by the invoice's string (m1, 110 sat)")

    # 4. the same invoice twice pays once
    if first:   # Kills hostpay-glue-already
        refused(f, "m1", first, "already_paid", "the paid invoice again")
    if inv2:
        r, why = host_send(f, "m2", inv2)
        check(r is not None and r[0] == 202, "the host pays m2's invoice of the whole cap (%s, %s)" % (r, why))
        r2, why2 = host_send(f, "m2", inv2)
        check(r2 is not None and r2[0] == 409 and why2 == "already_paid",
              "the same invoice again while it is pending or paid: 409 already_paid (%s, %s)" % (r2, why2))
        check(host_state(f, inv2, "done") == "done", "m2's invoice is paid")
        credit(f, "m2", H.CAP)
        f.check_money("the same invoice twice: paid once, m2 at the cap")
        above_cap(f, "m2", 1000, "m2 at the cap: 1,000 sat more")

    # 5. the host killed right after its update_add_htlc has gone
    restart_with(f, f.host, ("--test-kill-after-send", "add:1"))
    wait_linked(f, ["m1", "m2", "m3"], first)
    inv = f.invoice("m3", 700)
    if not check(inv is not None, "kill after the add: m3's invoice"):
        return   # the host would stop at its next add
    if inv:
        marks = {n: m.proc.mark() for n, m in f.members.items()}
        f.host.proc.send(cmd(HOSTPAY, (12, bytes.fromhex(f.members["m3"].chan)), (14, inv)))
        hit = f.host.proc.wait_for(r"test-kill after-send kind=1034 m=1 ", timeout=30)
        check(hit is not None, "kill after the add: the host passes its kill point after its first update_add_htlc")
        code = f.host.proc.exit_code(30)
        check(code == 70, "kill after the add: the host exits 70 (%s)" % code)
        _, pays = f.journal_money(f.host)
        check((pays or {}).get(inv[:8].hex()) == "pending",
              "kill after the add: the record was saved before the send: the host's journal holds the payment as "
              "pending (%s)" % (pays or {}).get(inv[:8].hex()))
        h = f.start(f.host)
        ok = all(h.wait_for(r"node-log chan-resumed channel=%s " % m.chan, timeout=30) is not None
                 for m in f.members.values()) and f.wait_reconnected(marks)
        check(ok, "kill after the add: the host is started again, every member reconnects")
        wait_linked(f, ["m1", "m2", "m3"], first)
        state = host_state(f, inv, "done")
        check(state == "done", "kill after the add: the payment completes after the host's restart (%s)" % state)
        credit(f, "m3", 700)
        f.check_money("after the host's kill after its add: paid once")

    # 6. the member killed right after its update_fulfill_htlc has gone
    m3 = f.members["m3"]
    f.stop(m3)
    f.start(m3, ("--test-kill-after-send", "fulfill:1"))
    check(m3.proc.wait_for(r"node-log chan-resumed channel=%s " % m3.chan, timeout=30) is not None,
          "kill after the fulfil: m3 runs with the switch")
    wait_linked(f, ["m3"], first)
    inv = f.invoice("m3", 800)
    if inv:
        r, why = host_send(f, "m3", inv)
        check(r is not None and r[0] == 202, "kill after the fulfil: the host sends 800 to m3 (%s, %s)" % (r, why))
        hit = m3.proc.wait_for(r"test-kill after-send kind=1036 m=1 ", timeout=30)
        check(hit is not None, "kill after the fulfil: m3 passes its kill point after its update_fulfill_htlc")
        code = m3.proc.exit_code(30)
        check(code == 70, "kill after the fulfil: m3 exits 70 (%s)" % code)
        f.start(m3)
        check(m3.proc.wait_for(r"node-log chan-resumed channel=%s " % m3.chan, timeout=30) is not None,
              "kill after the fulfil: m3 resumes its channel")
        wait_linked(f, ["m3"], first)
        state = host_state(f, inv, "done")
        check(state == "done", "kill after the fulfil: the payment completes after m3's restart (%s)" % state)
        credit(f, "m3", 800)
        f.check_money("after m3's kill after its fulfil: paid once")

    # 7. two host payments at once: two members, then twice the same member
    a, b = f.invoice("m1", 1100), f.invoice("m3", 300)
    if a and b:
        ra, rb = host_send(f, "m1", a), host_send(f, "m3", b)
        check(ra[0] is not None and ra[0][0] == 202 and rb[0] is not None and rb[0][0] == 202,
              "two at once, two members: both sent (%s, %s)" % (ra, rb))
        check(host_state(f, a, "done") == "done" and host_state(f, b, "done") == "done", "two at once, two members: both done")
        credit(f, "m1", 1100)
        credit(f, "m3", 300)
        f.check_money("two host payments at once, two members")
    a, b = f.invoice("m1", 250), f.invoice("m1", 350)
    if a and b:
        ra, rb = host_send(f, "m1", a), host_send(f, "m1", b)
        check(ra[0] is not None and ra[0][0] == 202 and rb[0] is not None and rb[0][0] == 202,
              "two at once, one member: both sent (%s, %s)" % (ra, rb))
        check(host_state(f, a, "done") == "done" and host_state(f, b, "done") == "done", "two at once, one member: both done")
        credit(f, "m1", 600)
        f.check_money("two host payments at once, one member")

    # 8. a host payment beside a member's payment through the host, sent at once
    a, b = f.invoice("m3", 900), f.invoice("m3", 400)
    if a and b:
        r, why = f.send("m1", a, 900)
        rb = host_send(f, "m3", b)
        check(r is not None and r[0] == 202 and rb[0] is not None and rb[0][0] == 202,
              "beside a forward: m1's payment and the host's own are both sent (%s %s, %s)" % (r, why, rb))
        check(f.pay_state("m1", a, "done") == "done" and host_state(f, b, "done") == "done",
              "beside a forward: both done")
        f.ledger["m1"] -= 900
        f.ledger["m3"] += 900
        credit(f, "m3", 400)
        f.check_money("a host payment beside a member's payment through the host")
    # the balances the host's payments gave are spent member to member
    f.pay("m1", "m3", 500)
    f.pay("m3", "m1", 1200)
    f.restart_host(kill=True)
    f.check_money("after the host's crash and restart")
    wait_linked(f, ["m1", "m2", "m3"], first)
    host_pay(f, "m1", 150, "host payment after the host's crash (m1, 150 sat)")

    # 8b. a member pays from the string, as in a release build (payment.md PM-4), and is told why it may not (PM-4a)
    s, dec = signed_invoice(f, "m3", 110)
    m1 = f.members["m1"].proc
    r, why = by_string(f, m1, C.PAY_SEND, (14, u64(10000)), (16, u64(110)), (18, u64(120)), (20, s))
    check(r is not None and r[0] == 202 and f.pay_state("m1", dec, "done") == "done",
          "m1 pays m3's invoice from its string (%s, %s)" % (r, why))
    f.ledger["m1"] -= 110
    f.ledger["m3"] += 110
    f.check_money("a member's payment by the invoice's string (110 sat)")
    r, why = f.send("m1", forged(dec, expires_at=int(time.time()) + 8 * 86400), 110)
    check(r is not None and r[0] == 409 and why == "already_paid", "the same hash again: already_paid (%s, %s)" % (r, why))
    # its own records full: 409 with the reason and what to wait for, not "try again". Kills hostpay-glue-member-full
    _, pays = f.journal_money(f.members["m1"])
    left = RECORDS - len(pays or {})
    check(pays is not None and 0 < left < RECORDS, "m1's journal holds %d payments" % len(pays or {}))
    for i in range(left):
        inv = f.invoice("m3", 100 + i)
        r, why = f.send("m1", inv, 100 + i) if inv else (None, "no invoice")
        if check(r is not None and r[0] == 202, "m1's records: filling, %d of %d (%s, %s)" % (i + 1, left, r, why)):
            check(f.pay_state("m1", inv, "done") == "done", "m1's records: payment %d is done" % (i + 1))
            f.ledger["m1"] -= 100 + i
            f.ledger["m3"] += 100 + i
    f.check_money("m1's records: 16 payments on record")
    inv = f.invoice("m3", 100)
    if inv:
        mark = m1.mark()
        r, why = f.send("m1", inv, 100)
        told = m1.wait_for(r'"reason":"records_full","pending":0,"free_at":(\d+),"free_block":(\d+)}', start=mark, timeout=5)
        check(r is not None and r[0] == 409 and why == "records_full" and told is not None and int(told.group(1)) > time.time(),
              "m1's 17th payment: 409 records_full, with a time and a block (%s, %s, %s)" % (r, why, told and told.groups()))
        f.check_money("m1's 17th payment refused")

    # 9. the host's records full: refused with the reason, and no paid invoice forgotten
    _, pays = f.journal_money(f.host)
    left = RECORDS - len(pays or {})
    check(pays is not None and 0 < left < RECORDS and all(s == "done" for s in pays.values()),
          "records full: the host's journal holds %d payments, all done" % len(pays or {}))
    sent = []
    for i in range(left):
        inv = f.invoice("m1", 200 + i)
        r, why = host_send(f, "m1", inv) if inv else (None, "no invoice")
        if check(r is not None and r[0] == 202, "records full: filling, %d of %d (%s, %s)" % (i + 1, left, r, why)):
            sent.append(host_state(f, inv, "done"))
            credit(f, "m1", 200 + i)
    check(sent == ["done"] * left, "records full: each is done in the host's journal (%s)" % sent)
    f.check_money("records full: 16 payments on record")
    inv = f.invoice("m1", 300)
    if inv and first:
        for when in ("", " after the host's restart"):   # Kills hostpay-glue-full
            hm = f.host.proc.mark()
            refused(f, "m1", inv, "records_full", "records full: a 17th payment%s" % when)
            # what to wait for (PM-4a): no payment is pending; a time and a block. Kills hostpay-glue-wait
            told = f.host.proc.wait_for(r'"reason":"records_full","pending":0,"free_at":(\d+),"free_block":(\d+)}',
                                        start=hm, timeout=5)
            check(told is not None and int(told.group(1)) > time.time(),
                  "records full%s: the answer says when a record is free (%s)" % (when, told and told.groups()))
            refused(f, "m1", first, "already_paid", "records full: the first invoice again%s" % when)
            if not when:
                f.restart_host()
                wait_linked(f, ["m1", "m2", "m3"], first)

    # 10. clean stops
    f.no_errors("the end")
    for p in f.parties():
        code = f.stop(p)
        check(code == 0, "%s stops cleanly (exit %s)" % (p.proc.name, code))
    jb = f.journal_balances()
    check(jb == f.wanted(), "every process stopped: every journal holds the ledger (%s, want %s)" % (jb, f.ledger))


if __name__ == "__main__":
    sys.exit(main())
