/* Calls the copied factory_payout.c under its upstream name. */
extern void factory_build_payouts(void);
int main(int argc, char **argv) {
    (void)argv;
    if (argc > 1000) factory_build_payouts();
    return 0;
}
