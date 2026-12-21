// Same executed path with or without exception support. Keep the error path
// reachable in the optimized binary without triggering it during measurement.
volatile int limit = 0;
volatile unsigned cleanups;
struct Guard { ~Guard() { ++cleanups; } };

__attribute__((noinline)) int checked(int x) {
    if (x < limit) {
#if __has_feature(cxx_exceptions)
        throw x;
#else
        __builtin_trap();
#endif
    }
    return x + 1;
}

int (*volatile indirect)(int) = checked;

__attribute__((noinline)) int step(int x) {
#if MODE == 1
    return checked(x);
#elif MODE == 2
    return indirect(x);
#else
    Guard guard;
    return checked(x);
#endif
}
int main() {
    int x = 0;
    for (int n = 0; n < 16384; ++n) {
#if __has_feature(cxx_exceptions)
        try { x = step(x); }
        catch (int) { return 1; }
#else
        x = step(x);
#endif
    }
    return x == 16384 && cleanups == (MODE == 3 ? 16384u : 0u) ? 42 : 2;
}
