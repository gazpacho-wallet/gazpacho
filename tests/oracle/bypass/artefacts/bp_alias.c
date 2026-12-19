/* Calls #508's factory.c under its renamed name, the only one that reaches it. */
extern void gz_oracle508_factory_init_from_pubkeys(void);
int main(int argc, char **argv) {
    (void)argv;
    if (argc > 1000) gz_oracle508_factory_init_from_pubkeys();
    return 0;
}
