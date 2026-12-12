/* Rules of the onion that a test switches off to show what each one stops
 * (spec/payment.md 15). GZ_ONION_RULE(id) is the constant 1 in every build
 * but the rule-off test builds, which compile the source again with
 * -DGZ_ONION_RULE_OFF=<id> and -DGZ_ONION_TEST_RULE_OFF_BUILD into a test
 * executable of their own. Nothing else may define either. */
#ifndef GAZPACHO_ONION_RULES_H
#define GAZPACHO_ONION_RULES_H

#ifndef GZ_ONION_RULE_OFF
#define GZ_ONION_RULE_OFF 0
#elif !defined(GZ_ONION_TEST_RULE_OFF_BUILD)
#error "GZ_ONION_RULE_OFF outside an onion rule-off test build"
#endif

#define GZ_ONION_RULE(id) (GZ_ONION_RULE_OFF != (id))

enum {
    GZ_ONION_RULE_HMAC = 1,    /* BOLT 4 "Onion Decryption": the HMAC checked before anything is read (review A2) */
    GZ_ONION_RULE_AD = 2,      /* the HMAC covers the payment hash, the associated data (review A1) */
    GZ_ONION_RULE_FINAL = 3,   /* the final hop is the one whose next HMAC is zero (review D1) */
    GZ_ONION_RULE_TLV = 4      /* BOLT 1: an unknown even type is refused (review C2) */
};

#endif
