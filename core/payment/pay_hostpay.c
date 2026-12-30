/* The host pays a member's invoice (payment.md 15a). Not written yet: the
 * outcome tests (tests/payment/test_payment_hostpay.c) come first and fail
 * against this. */
#include "pay_internal.h"

int pay_host_pays(const gz_pay_t *p, uint32_t ch, const uint8_t hash[32])
{
    (void)p;
    (void)ch;
    (void)hash;
    return 0;
}

uint64_t pay_host_offered(const gz_pay_t *p, uint32_t ch)
{
    (void)p;
    (void)ch;
    return 0;
}

int pay_host_onion(gz_pay_t *p, uint32_t ch, uint64_t id, uint8_t onion[GZ_PAY_ONION_LEN])
{
    (void)p;
    (void)ch;
    (void)id;
    (void)onion;
    return 0;
}

gz_pay_err_t gz_pay_host_send(gz_pay_t *p, uint32_t ch, const uint8_t request_id[GZ_PAY_REQ_LEN], const gz_pay_invoice_t *inv,
                              uint8_t *why, gz_pay_out_t *out)
{
    (void)p;
    (void)ch;
    (void)request_id;
    (void)inv;
    (void)why;
    (void)out;
    return GZ_PAY_E_ARG;
}

int pay_host_on_fulfill(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w)
{
    (void)p;
    (void)ch;
    (void)w;
    return 0;
}

int pay_host_on_fail(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w)
{
    (void)p;
    (void)ch;
    (void)w;
    return 0;
}

int pay_host_on_refused(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w)
{
    (void)p;
    (void)ch;
    (void)w;
    return 0;
}

void pay_host_step(gz_pay_t *p, gz_pay_out_t *out)
{
    (void)p;
    (void)out;
}
