/* Stand-ins for the three factory_payout.c functions a copy of #508's
   factory.c calls, as someone would write to link it without the original. */
int factory_build_payouts(void);
void factory_free_payouts(void);
int factory_sign_payouts_local(void);
int factory_build_payouts(void) { return 0; }
void factory_free_payouts(void) {}
int factory_sign_payouts_local(void) { return 0; }
