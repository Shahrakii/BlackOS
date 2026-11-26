#include <kernel.h>

/* Minimal compiler-rt helpers for 32-bit freestanding code. */
u64 __udivdi3(u64 a, u64 b)
{
    if (!b) return 0;
    if (a < b) return 0;
    u64 q = 0, rem = 0;
    for (int i = 63; i >= 0; i--) {
        rem = (rem << 1) | ((a >> i) & 1ULL);
        if (rem >= b) {
            rem -= b;
            q |= (1ULL << i);
        }
    }
    return q;
}

u64 __umoddi3(u64 a, u64 b)
{
    if (!b) return 0;
    if (a < b) return a;
    u64 rem = 0;
    for (int i = 63; i >= 0; i--) {
        rem = (rem << 1) | ((a >> i) & 1ULL);
        if (rem >= b) rem -= b;
    }
    return rem;
}
