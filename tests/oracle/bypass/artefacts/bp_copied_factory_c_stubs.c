/* Calls the copied factory.c under its upstream name. */
extern void factory_build_tree(void);
int main(int argc, char **argv) {
    (void)argv;
    if (argc > 1000) factory_build_tree();
    return 0;
}
