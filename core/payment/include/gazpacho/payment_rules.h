/* Rules of the payment engine that a test switches off to show the loss
 * each one prevents (spec/payment.md 15: "Each rule's test also runs with
 * the rule switched off and must then show the loss or the double
 * payment").
 *
 * GZ_PAY_RULE(id) is the constant 1 in every build but the rule-off test
 * builds, which compile the sources again with -DGZ_PAY_RULE_OFF=<id> and
 * -DGZ_PAY_TEST_RULE_OFF_BUILD into a test executable of their own. Nothing
 * else may define either: a production object never has a rule off. */
#ifndef GAZPACHO_PAYMENT_RULES_H
#define GAZPACHO_PAYMENT_RULES_H

#ifndef GZ_PAY_RULE_OFF
#define GZ_PAY_RULE_OFF 0
#elif !defined(GZ_PAY_TEST_RULE_OFF_BUILD)
#error "GZ_PAY_RULE_OFF outside a payment rule-off test build"
#endif

#define GZ_PAY_RULE(id) (GZ_PAY_RULE_OFF != (id))

enum {
    GZ_PAY_RULE_P1 = 1,          /* PM-3, P1: the invoice is saved before it is returned */
    GZ_PAY_RULE_ONCE = 2,        /* PM-14 step 3: an invoice is paid once */
    GZ_PAY_RULE_SECRET = 3,      /* PM-14 step 4: payment_secret matches */
    GZ_PAY_RULE_FINAL_AMT = 4,   /* PM-14 step 5: the amount at least the invoice's */
    GZ_PAY_RULE_REQUEST = 5,     /* PM-8 step 1, SL2-C2: one payment per request_id */
    GZ_PAY_RULE_IN_DELTA = 6,    /* PM-10 step 7, S2-D9 plus one A: the host's incoming delta */
    GZ_PAY_RULE_STOP_PAYER = 7,  /* PM-10 step 4 (b), (c), PM-D3: the payer's stop dates */
    GZ_PAY_RULE_P4 = 8,          /* PM-11 step 3, S2-D4: the learned preimage on record on receipt */
    GZ_PAY_RULE_ROUTING = 9,     /* PM-4: the fee within the person's routing limit */
    GZ_PAY_RULE_STOP_PAYEE = 10, /* PM-10 step 4 (a), exit.md 4.4: no payment toward m after host_stop_credit(m) */
    GZ_PAY_RULE_H22 = 11,        /* safety-rule.md H22, SL2-C3c: a restored host proves its records current first */
    GZ_PAY_RULE_FWD_ID = 12,     /* payment.md 9, P4 (second review of #201, F1): a forward that lost its
                                    outgoing add keeps no channel id (ids are reused after a reconnection);
                                    a fulfil is matched by its payment hash */
    GZ_PAY_RULE_DEADLINE = 13,   /* PM-13, PM-D10 (F2): the host's go-on-chain deadlines signalled */
    GZ_PAY_RULE_CREDIT = 14,     /* PM-17, SL2-C5: the payee shows done only once the fulfil's removal is irrevocable
                                    (14, not 12: decision C486, numbers first come, never reused) */
    GZ_PAY_RULE_FREEZE = 15,     /* local-api.md 4.10 IL-5 step 1 (B0-4, B0-13): while the lock is due, no
                                    secret is released and no payment is offered; new incoming ones are failed back */
    /* payment.md Part 2, paying out to the wider network (gazpacho/payment_ext.h) */
    GZ_PAY_RULE_QUOTE_SIG = 16,  /* PW-4 step 2: the quote verifies under the host's long-term key */
    GZ_PAY_RULE_QUOTE_FEE = 17,  /* PW-4 step 3: host_fee is the frozen terms' fee, recomputed by the member */
    GZ_PAY_RULE_QUOTE_TOTAL = 18,/* PW-5: never more than the total the person confirmed */
    GZ_PAY_RULE_PAY_DELTA = 19,  /* PW-8 step 5, PW-D12: the node's limit leaves K_out before h_in − Δ_in */
    GZ_PAY_RULE_NODE_TIP = 20,   /* PW-8 step 5, HN-7a: the node's limit counted from the later of the two tips */
    GZ_PAY_RULE_QUOTE_AMT = 21,  /* PW-8 step 3: the add's amount is exactly the quoted amt_in */
    /* Slice 5 piece 2: the node's limit and the host's node port (gazpacho/host_node.h) */
    GZ_PAY_RULE_NODE_CAP = 22,   /* PW-8 step 5, D-273-1 (tentative): the node's limit at most the quoted route
                                    room, cltv_budget − K_out + PAY_PAD */
    GZ_PAY_RULE_HN_TRACK = 23,   /* host-node.md HN-1a: track before every pay; a known payment never restarted */
    GZ_PAY_RULE_HN_LIMITS = 24,  /* HN-1b: the fee and CLTV limits passed as hard limits; no pay without them */
    GZ_PAY_RULE_HN_NO_ANSWER = 25, /* HN-1c: no answer is never a failure; track decides */
    GZ_PAY_RULE_HN_READBACK = 26,  /* HN-3b: the hold invoice read back, every field the engine's */
    GZ_PAY_RULE_HN_READY = 27,     /* HN-7a: the node on our network and key, synced, its tip within 2 blocks; the
                                      limit recounted from the node's tip at the call (review A of #279, L-2) */
    GZ_PAY_RULE_HN_LOST = 28,      /* review A of #279, L-1: a pay that got no answer is not "never started" on
                                      track's unknown; a late request may still pay */
    GZ_PAY_RULE_HN_PREIMAGE = 29,  /* review B of #279, M-b2: a succeeded answer counts only when
                                      SHA256(preimage) is the payment hash */
    /* Slice 5 piece 3: the engine's wider payments (gazpacho/payment_ext.h) */
    GZ_PAY_RULE_EXT_ONCE = 30,     /* D-s5p2-7, payment.md 25: one pay call per ext_pay, by the run that made it;
                                      after a restart, or a lost answer, only track; unknown fails back only once
                                      gz_hn_lost_pay_final holds */
    GZ_PAY_RULE_P8 = 31,           /* P8: ext_pay journaled before the node's pay */
    GZ_PAY_RULE_EXT_IN_FLIGHT = 32, /* PW-9 step 5: no failure back while the node's payment is in flight */
    /* the host pays a member's invoice (payment.md 15a) */
    GZ_PAY_RULE_HOST_CAP = 33,     /* HP-4: the host's own payment keeps the member's sum at or below UNPROTECTED_MAX */
    GZ_PAY_RULE_HOST_OWN = 34,     /* HP-3: only the invoice of the channel's own member, made for that channel */
    GZ_PAY_RULE_HOST_ONE = 35      /* HP-9: no second payment of a hash toward a member beside the host's own */
};

#endif
