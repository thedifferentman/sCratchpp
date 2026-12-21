#include <exception>
#include <cstdlib>
#include <new>
#include <optional>
#include <functional>
#include <string>
#include <stdexcept>
#include <vector>
#include <cstring>

namespace {
volatile int trace, destroyed, trigger = 1;
struct Base { int value; };
struct Error : Base {
    explicit Error(int n) : Base{n} {}
    ~Error() { ++destroyed; }
};
struct Guard {
    int n;
    ~Guard() {
        if (std::uncaught_exceptions() == 1) {
            try { throw 9; } catch (int k) { trace = trace * 10 + n + k - 9; }
        }
    }
};
__attribute__((noinline)) int fail(int n) {
    if (trigger) throw Error(n);
    return 0;
}
__attribute__((noinline)) int transit(int n) {
    int result = fail(n);
    trace = 99;
    return result;
}
int (*volatile indirect)(int) = transit;
__attribute__((noinline)) int recurse(int n) {
    Guard guard{n};
    if (n > 1) return recurse(n - 1);
    return indirect(42);
}
__attribute__((noinline)) void middle() {
    try { recurse(3); }
    catch (double) { trace = 98; }
    catch (const Base& e) {
        trace = trace * 10 + (e.value - 38);
        try { throw 6; } catch (...) {}
        throw;
    }
}
__attribute__((noinline)) void boundary() noexcept { fail(7); }
void terminate_handler() { std::_Exit(std::current_exception() ? 42 : 2); }
}

int main() {
#if MODE == 1
    try { middle(); }
    catch (const Error& e) {
        if (e.value != 42 || trace != 1234 || destroyed || std::uncaught_exceptions()) return 1;
    } catch (...) { return 2; }
    if (destroyed != 1 || std::current_exception()) return 3;
    trigger = 0;
    if (recurse(3) != 0 || trace != 99) return 4;
#elif MODE == 2
    std::exception_ptr p;
    try { fail(42); } catch (...) { p = std::current_exception(); }
    if (!p || destroyed) return 5;
    try { std::rethrow_exception(p); }
    catch (const Base& b) { if (b.value != 42 || p != std::current_exception()) return 6; }
    p = nullptr;
    if (destroyed != 1) return 7;
    try { std::rethrow_exception(std::make_exception_ptr(42)); }
    catch (int n) { return n; }
    return 8;
#elif MODE == 3
    std::set_terminate(terminate_handler);
    try { boundary(); } catch (...) { return 9; }
    return 10;
#elif MODE == 4
    std::set_terminate(terminate_handler);
    return transit(42);
#elif MODE == 5
    try { throw std::runtime_error("message"); }
    catch (const std::exception& e) {
        if (std::strcmp(e.what(), "message")) return 11;
        ++trace;
    }
    try { std::vector<int> v; return v.at(trigger); }
    catch (const std::logic_error& e) { if (*e.what()) ++trace; }
    try { return std::optional<int>().value(); }
    catch (const std::bad_optional_access&) { ++trace; }
    if (trace != 3) return 12;
#elif MODE == 6
    for (int n = 0; n < 150; ++n) {
        try { fail(n); } catch (Error& e) { if (e.value != n) return 13; }
    }
    if (destroyed != 150) return 14;
    try { ::operator delete(::operator new(100000)); }
    catch (const std::bad_alloc&) { return 42; }
    return 15;
#elif MODE == 7
    int value = 42;
    try { throw &value; } catch (int* p) { return *p; }
    return 16;
#elif MODE == 8
    try { throw 42; } catch (int n) {
        try { throw 8; } catch (int k) { if (k != 8) return 17; }
        return n;
    }
    return 18;
#elif MODE == 9
    struct Object {
        Guard member{1};
        Object() { fail(5); }
        ~Object() { trace = 97; }
    };
    for (int n = 0; n != 2; ++n) {
        try { static Object o; }
        catch (const Error& e) { if (e.value != 5) return 19; }
    }
    if (trace != 11 || destroyed != 2) return 20;
#elif MODE == 10
    void* blocks[32];
    unsigned count = 0;
    for (unsigned size = 131072; size; size /= 2) {
        while (count < 32 && (blocks[count] = std::malloc(size))) ++count;
    }
    try { ::operator delete(::operator new(512)); }
    catch (const std::bad_alloc&) { ++trace; }
    while (count) std::free(blocks[--count]);
    if (trace != 1) return 21;
#elif MODE == 11
    std::function<int()> empty;
    try { return empty(); } catch (const std::bad_function_call&) { ++trace; }
    try { return std::stoi("xyz"); } catch (const std::invalid_argument&) { ++trace; }
    try { throw std::overflow_error(std::string("overflow")); }
    catch (std::runtime_error e) { if (!std::strcmp(e.what(), "overflow")) ++trace; }
    if (trace != 3) return 22;
#elif MODE == 12
    struct Dynamic {
        ~Dynamic() { if (std::uncaught_exceptions()) ++trace; }
    };
    try {
        Dynamic guard;
        volatile auto *data = static_cast<int *>(__builtin_alloca(16 * trigger));
        *data = 42;
        fail(*data);
    } catch (const Base& b) { if (b.value == 42 && trace == 1) return 42; }
    return 23;
#endif
    return 42;
}
