#include <var.hpp>
#include <algorithm>
#include <array>
#include <vector>
#include <utility>
#include <cstring>
#include <cstdint>
#include <limits>
using scratch::var;

static_assert(sizeof(var) == 1 && alignof(var) == 1);
static_assert(!std::is_trivially_copyable<var>::value);
static_assert(!std::is_trivially_move_constructible<var>::value);
static var global(12345.5);
struct Mixed { unsigned char before; var number; unsigned char after; };
__attribute__((noinline)) var recurse(int n) {
    var here(n + 0.25);
    if (!n) return here;
    var child = recurse(n - 1);
    return here + child;
}
__attribute__((noinline)) var by_value(var a) { a += 0.5; return a; }
static std::uint64_t bits(double d) {
    std::uint64_t value; std::memcpy(&value, &d, sizeof value); return value;
}
static double from_bits(std::uint64_t value) {
    double d; std::memcpy(&d, &value, sizeof value); return d;
}
int main() {
    var a, b(1000000), c(0.125);
    if (a != 0 || b != 1000000 || c.to_double() != 0.125) return 1;
    a = b; b += 3;
    if (a != 1000000 || b != 1000003) return 2;
    a = a; a = std::move(a);
    if (a != 1000000) return 3;
    var d(std::move(c));
    if (d.to_double() != 0.125 || c.to_double() != 0.125) return 4;
    d = 0.5; d += 1; d *= 4; d -= 1; d /= 2;
    if (d.to_double() != 2.5 || d.to_int() != 2) return 5;
    if ((2 + d * 3).to_double() != 9.5) return 6;
    if ((var(-7) % 3) != 2 || (var(7) % -3) != -2) return 7;
    if (!(d > 2 && d >= 2.5 && d < 3 && d <= 2.5 && d != 9)) return 8;
    if (!static_cast<bool>(d) || static_cast<bool>(var(0))) return 9;
    var previous = d++; --d;
    if (previous.to_double() != 2.5 || d.to_double() != 2.5) return 10;
    if (abs(-d) != d || floor(d) != 2 || ceil(d) != 3 || round(var(-2.5)) != -2) return 11;
    if (sqrt(var(81)) != 9 || sin(var(90)) != 1 || cos(var(0)) != 1) return 12;
    if (var(4294967295U).to_double() != 4294967295.0) return 13;
    if (var(-2147483647 - 1).to_double() != -2147483648.0) return 14;
    if (var(9007199254740991ULL).to_double() != 9007199254740991.0) return 15;
    if (var(-9007199254740991LL).to_double() != -9007199254740991.0) return 16;
    if (var(0.125f).to_double() != 0.125) return 17;
    Mixed item{211, var(1000000.25), 197};
    Mixed copy = item; item.number += 0.5;
    if (copy.number.to_double() != 1000000.25 || item.number.to_double() != 1000000.75 || item.before != 211 || item.after != 197) return 18;
    std::array<var, 4> array{var(1.25), var(2000000), var(-0.5), var(8)};
    if (reinterpret_cast<std::uintptr_t>(&array[3]) - reinterpret_cast<std::uintptr_t>(&array[0]) != 3) return 19;
    auto array_copy = array; array[1] = 0;
    if (array_copy[1] != 2000000) return 20;
    std::vector<var> values;
    for (int i = 0; i < 24; ++i) values.emplace_back(i + 0.25);
    for (int i = 0; i < 24; ++i) if (values[i].to_double() != i + 0.25) return 21;
    auto values_copy = values; values[0] = 55;
    if (values_copy[0].to_double() != 0.25) return 22;
    values.insert(values.begin() + 2, var(999.5)); values.erase(values.begin() + 3);
    if (values[2].to_double() != 999.5 || values[3].to_double() != 3.25) return 23;
    std::sort(values.begin(), values.end());
    if (values.front().to_double() != 1.25 || values.back().to_double() != 999.5) return 24;
    var* heap = new var[3]; heap[0] = 0.125; heap[1] = heap[0] + 500000; heap[2] = heap[1];
    if (heap[2].to_double() != 500000.125) return 25;
    delete[] heap;
    if (recurse(5).to_double() != 16.5) return 26;
    var original(7.25); var returned = by_value(original);
    if (original.to_double() != 7.25 || returned.to_double() != 7.75) return 27;
    if (global.to_double() != 12345.5) return 28;
    const std::uint64_t patterns[] = {
        0ULL, 0x8000000000000000ULL, 1ULL, 3ULL, 0x8000000000000001ULL,
        0x000fffffffffffffULL, 0x0010000000000000ULL,
        0x7fefffffffffffffULL, 0xffefffffffffffffULL,
        0x3fd5555555555555ULL, 0x7ff0000000000000ULL, 0xfff0000000000000ULL,
        0x7ff8000000000000ULL
    };
    for (auto p : patterns) {
        var native(from_bits(p));
        if (bits(native.to_double()) != p) return 29;
    }
    if (bits((var(1) / var(0)).to_double()) != 0x7ff0000000000000ULL) return 30;
    if (bits((-var(0)).to_double()) != 0x8000000000000000ULL) return 31;
    if (var(-3.75).to_int() != -3 || var(4294967295U).to_int() != -1) return 32;
    if (scratch::sqrt(var(81)) != 9 || tan(var(0)) != 0 || round(asin(var(1))) != 90 || acos(var(1)) != 0 || round(atan(var(1))) != 45) return 33;
    if (log(var(1)) != 0 || log10(var(1)) != 0 || floor(exp(var(1))) != 2 || exp10(var(2)) != 100) return 34;
    return 0;
}
