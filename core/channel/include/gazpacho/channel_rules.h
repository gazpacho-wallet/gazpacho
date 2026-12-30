/* Rules that a test switches off to show the loss each one prevents
 * (spec/channel.md 19: "Each rule's test is also run with the rule switched
 * off and must then show the loss").
 *
 * GZ_CH_RULE(id) is the constant 1 in every build but the rule-off test
 * builds, which compile the sources again with -DGZ_CH_RULE_OFF=<id> and
 * -DGZ_CH_TEST_RULE_OFF_BUILD into a test executable of their own. Nothing
 * else may define either: a production object never has a rule off. */
#ifndef GAZPACHO_CHANNEL_RULES_H
#define GAZPACHO_CHANNEL_RULES_H

#ifndef GZ_CH_RULE_OFF
#define GZ_CH_RULE_OFF 0
#elif !defined(GZ_CH_TEST_RULE_OFF_BUILD)
#error "GZ_CH_RULE_OFF outside a rule-off test build"
#endif

#define GZ_CH_RULE(id) (GZ_CH_RULE_OFF != (id))

enum {
    GZ_CH_RULE_TOPUP = 1,      /* 4.5: a member balance below 330 is raised to 330 at the host's cost */
    GZ_CH_RULE_FLOOR = 2,      /* 7.1, L10: the host's output keeps max(P(r), 330) */
    GZ_CH_RULE_HOST_SEQ = 3,   /* 4.1, C8: the host's commitment's input nSequence is 1 */
    GZ_CH_RULE_TRIM = 4,       /* 4.6, 10.3a: payments below htlc_min have no output */
    GZ_CH_RULE_SIGHASH = 5,    /* CN-12: HTLC signatures verify under SIGHASH_ALL only */
    GZ_CH_RULE_SECRET = 6,     /* 3.3, CH-23: a revealed secret is accepted only if its point matches */
    GZ_CH_RULE_PCS_SEED = 7,   /* keys.md 12.3: the member's shachain seed commits to the funding outpoint */
    GZ_CH_RULE_CH1 = 8,        /* CN-3a, CH-1: a channel signature spends the derived funding outpoint only */
    GZ_CH_RULE_NONCE_ONCE = 9, /* CN-8: a secret nonce completes one commitment once, then is erased */
    GZ_CH_RULE_REVEAL = 10,    /* 9.3: a per-commitment secret is released only for a superseded commitment */
    GZ_CH_RULE_SAVE_FIRST = 11, /* 9.4: each batch (S1 to S5) is saved before the messages that depend on it */
    GZ_CH_RULE_RELEASE = 12,    /* 9.2 CH-12: a payment secret leaves only once the payment is irrevocably committed */
    GZ_CH_RULE_FEE_BOUNDS = 13, /* 6.2 CN-15: the member fails the channel on an update_fee out of bounds */
    GZ_CH_RULE_REFUSE = 14,     /* 7.4: a refused update is in no commitment the member completes */
    GZ_CH_RULE_BEHIND = 15,     /* 12.2: a side proven behind completes and broadcasts nothing more */
    GZ_CH_RULE_CAPS = 16,       /* 7.3 L2, L2a, L4, L5: the caps on balance and pending incoming */
    GZ_CH_RULE_BUDGET = 17,     /* 7.3 L6, L7: one budget for unprotected value (CH-25), coinless cap (P-1) */
    GZ_CH_RULE_EXPIRY = 18,     /* 7.3 L8: an incoming payment too close to its expiry is failed back */
    GZ_CH_RULE_COPY_WAIT = 19,  /* 7.3 L9, CH-20 (b): above UNPROTECTED_MAX, no release before a copy's ack */
    GZ_CH_RULE_RATE = 20,       /* 6.2 CN-15a: no commitment co-signed or completed below R or without anchor */
    GZ_CH_RULE_GUARD = 21,      /* 9.4 S3, R6: the guard's revoked_high is written with every revocation */
    GZ_CH_RULE_PENALTY_RATE = 22, /* 10.3a: every penalty's one rung at penalty_rate, never below */
    GZ_CH_RULE_HOLD = 23,         /* 7.4: the host keeps a refused payment it signed until that commitment is revoked */
    GZ_CH_RULE_RELEASED = 24,     /* 13.3, 7.4: a released secret is final: its fulfil survives a reconnection, never failed back */
    GZ_CH_RULE_WATCH_BREACH = 25, /* 10.1, SL2-E1b: the funding output spent by a revoked host commitment
                                     is answered with every penalty of that commitment */
    GZ_CH_RULE_WATCH_SECOND = 26, /* 10.3, SL2-E1b: a revoked commitment's payment output spent by its HTLC
                                     transaction is answered with that output's second-stage penalty */
    GZ_CH_RULE_INVOICE = 27,      /* keys.md 12.1, payment.md PM-2, SL2-E2a: the node key signs only its own
                                     invoices: its own key as payee, the wallet's network, an amount, a secret */
    GZ_CH_RULE_BALANCE = 28,      /* row 234, SL2-E2b: no balance shown before every automatic spend of the
                                     channel is recorded (chan_spend saved before the broadcast) */
    GZ_CH_RULE_LOCKED_FACT = 29,  /* SL2-D1, UX-D3: a claim the locked watcher wrote is a fact only once the
                                     chain shows the penalty it names confirmed */
    GZ_CH_RULE_COPY_FULL = 30,    /* SL2-D2, JR-1, 4.1: a design-2 copy missing the payouts or the leaf
                                     transaction does not count */
    GZ_CH_RULE_ON_CHAIN_BY = 31,  /* SL2-D3b, P-1: a released payment not removed starts leaving alone at
                                     go_on_chain_by(h) = h - min_expiry_delta, not at h */
    GZ_CH_RULE_FEE_ORDER = 32,    /* SL2-D3c, row 186: wallet coins go to children in the order penalty,
                                     payment claim, payout, exit step */
    GZ_CH_RULE_ONE_COIN = 33,     /* SL2-D3c, exit.md 5.1: one coin per concurrent child, never offered twice */
    GZ_CH_RULE_GATE_FAILED = 34,  /* CN-18, safety-rule.md 12: a member holding a balance whose factory fails the
                                     gate freezes: nothing it is owed is failed back or lowered */
    GZ_CH_RULE_CLAIM_DELAY = 35,  /* CLAIM-SAFETY 1.4, CE-1: the host's HTLC-timeout of a payment to the member
                                     carries nSequence D, so only the member's claim spends it for D blocks */
    GZ_CH_RULE_CLAIM_LOCKS = 36,  /* CLAIM-SAFETY 5.1, CE-4: each claim rung above the first is held back by its
                                     own BIP 68 lock, so a holder can broadcast only the rungs that have matured */
    GZ_CH_RULE_SG_BALANCE = 37,   /* signer-process.md 5.10 P-5, 5.11 C3 (A5): the signer signs only a state whose
                                     member balance follows from the last one it signed, within its cap */
    GZ_CH_RULE_REFUSE_OPEN = 38,  /* 7.4, 12.1: a refusal repeated, or lost with the connection, never fails an
                                     honest channel (ids, the count of crossing signatures, the closing round) */
    GZ_CH_RULE_FLOOR_AHEAD = 39,  /* 7.1: no payment or fee change is offered that could break the host's floor on a
                                     commitment still to come, with the updates in flight and what the member's
                                     slots can still hold */
    GZ_CH_RULE_FLOOR_AHEAD_MEMBER = 40   /* 7.1: the member's own part of 39, a second line: honest pairs hold by the
                                            host's part alone (off: 39 at the host only) */
};

#endif
