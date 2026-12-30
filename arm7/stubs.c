// libgcc in this toolchain lacks the no-op barrier the SDK linker scripts expect
void __sync_synchronize_none(void) {}
void _exit(int c) { (void)c; while (1); }
