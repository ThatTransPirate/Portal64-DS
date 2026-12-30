// libgcc in this toolchain lacks the no-op barrier the SDK linker scripts expect
void __sync_synchronize_none(void) {}

// The filesystem half of libnds' C library is not built (all data is linked in)
#include <stddef.h>
#include <sys/types.h>
#include <sys/time.h>
ssize_t stdin_fn_read(void *f, void *p, size_t n) { (void)f; (void)p; (void)n; return 0; }
void _exit(int c) { (void)c; while (1); }
int gettimeofday(struct timeval *tv, void *tz) { (void)tz; if (tv) { tv->tv_sec = 0; tv->tv_usec = 0; } return 0; }
