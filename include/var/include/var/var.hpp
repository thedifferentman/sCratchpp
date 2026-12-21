#pragma once
#include <cstdint>
#include <type_traits>

// sCr++ target extension: one addressable cell, not a byte representation.
namespace scratch {
namespace var_detail {
void assign_double(unsigned destination, const double& source);
}

class var {
    unsigned char slot_; // Address reservation only. NEVER load this as i8.
    struct uninitialized {};
    explicit var(uninitialized) noexcept {}
    static unsigned address(const void* p) noexcept {
        // sCr++ data addresses are <= 200000; do not use this header for native targets.
        return static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(p));
    }
    unsigned address() const noexcept { return address(&slot_); }
    void assign_int(int n) noexcept {
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM=%1"
                     : : "r"(address()), "r"(n) : "memory");
    }
public:
    var() noexcept { assign_int(0); }
    template<class T, std::enable_if_t<std::is_arithmetic<T>::value, int> = 0>
    var(T value) noexcept {
        if constexpr (std::is_integral<T>::value && sizeof(T) <= 4) {
            if constexpr (std::is_unsigned<T>::value && sizeof(T) == 4) {
                assign_int(static_cast<int>(value & 0x7fffffffU));
                if (value > 0x7fffffffU) {
                    asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                        "(operator_add NUM1=(data_itemoflist LIST=\"__scl_memory\" INDEX=%0) NUM2=2147483648)"
                        : : "r"(address()) : "memory");
                }
            } else assign_int(static_cast<int>(value));
        } else {
            // Only the C++/Scratch boundary uses IEEE bytes. Native arithmetic does not.
            const double number = static_cast<double>(value);
            var_detail::assign_double(address(), number);
        }
    }
    var(const var& other) noexcept { *this = other; }
    var(var&& other) noexcept { *this = other; }
    var& operator=(const var& other) noexcept {
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 "
                     "ITEM=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1)"
                     : : "r"(address()), "r"(other.address()) : "memory");
        return *this;
    }
    var& operator=(var&& other) noexcept { return *this = static_cast<const var&>(other); }
    // User-defined copy/move deliberately prevent trivial byte relocation.
    ~var() = default;
    double to_double() const noexcept {
        double result;
        asm volatile("data_itemoflist LIST=\"__scl_memory\" INDEX=%1"
                     : "=r"(result) : "r"(address()) : "memory");
        return result;
    }
    int to_int() const noexcept {
        int result;
        asm volatile("data_itemoflist LIST=\"__scl_memory\" INDEX=%1"
                     : "=r"(result) : "r"(address()) : "memory");
        return result;
    }
    explicit operator double() const noexcept { return to_double(); }
    explicit operator int() const noexcept { return to_int(); }
    explicit operator bool() const noexcept { return *this != var(0); }
    var& operator+=(const var& other) noexcept {
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_add NUM1=(data_itemoflist LIST=\"__scl_memory\" INDEX=%0) "
                     "NUM2=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(address()), "r"(other.address()) : "memory");
        return *this;
    }
    friend var operator+(const var& left, const var& right) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_add NUM1=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1) "
                     "NUM2=(data_itemoflist LIST=\"__scl_memory\" INDEX=%2))"
                     : : "r"(result.address()), "r"(left.address()), "r"(right.address()) : "memory");
        return result;
    }
    var& operator-=(const var& other) noexcept {
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_subtract NUM1=(data_itemoflist LIST=\"__scl_memory\" INDEX=%0) "
                     "NUM2=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(address()), "r"(other.address()) : "memory");
        return *this;
    }
    friend var operator-(const var& left, const var& right) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_subtract NUM1=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1) "
                     "NUM2=(data_itemoflist LIST=\"__scl_memory\" INDEX=%2))"
                     : : "r"(result.address()), "r"(left.address()), "r"(right.address()) : "memory");
        return result;
    }
    var& operator*=(const var& other) noexcept {
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_multiply NUM1=(data_itemoflist LIST=\"__scl_memory\" INDEX=%0) "
                     "NUM2=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(address()), "r"(other.address()) : "memory");
        return *this;
    }
    friend var operator*(const var& left, const var& right) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_multiply NUM1=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1) "
                     "NUM2=(data_itemoflist LIST=\"__scl_memory\" INDEX=%2))"
                     : : "r"(result.address()), "r"(left.address()), "r"(right.address()) : "memory");
        return result;
    }
    var& operator/=(const var& other) noexcept {
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_divide NUM1=(data_itemoflist LIST=\"__scl_memory\" INDEX=%0) "
                     "NUM2=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(address()), "r"(other.address()) : "memory");
        return *this;
    }
    friend var operator/(const var& left, const var& right) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_divide NUM1=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1) "
                     "NUM2=(data_itemoflist LIST=\"__scl_memory\" INDEX=%2))"
                     : : "r"(result.address()), "r"(left.address()), "r"(right.address()) : "memory");
        return result;
    }
    var& operator%=(const var& other) noexcept {
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_mod NUM1=(data_itemoflist LIST=\"__scl_memory\" INDEX=%0) "
                     "NUM2=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(address()), "r"(other.address()) : "memory");
        return *this;
    }
    friend var operator%(const var& left, const var& right) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_mod NUM1=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1) "
                     "NUM2=(data_itemoflist LIST=\"__scl_memory\" INDEX=%2))"
                     : : "r"(result.address()), "r"(left.address()), "r"(right.address()) : "memory");
        return result;
    }
    friend bool operator==(const var& left, const var& right) noexcept {
        bool result;
        asm volatile("operator_equals OPERAND1=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1) "
                     "OPERAND2=(data_itemoflist LIST=\"__scl_memory\" INDEX=%2)"
                     : "=r"(result) : "r"(left.address()), "r"(right.address()) : "memory");
        return result;
    }
    friend bool operator<(const var& left, const var& right) noexcept {
        bool result;
        asm volatile("operator_lt OPERAND1=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1) "
                     "OPERAND2=(data_itemoflist LIST=\"__scl_memory\" INDEX=%2)"
                     : "=r"(result) : "r"(left.address()), "r"(right.address()) : "memory");
        return result;
    }
    friend bool operator>(const var& left, const var& right) noexcept {
        bool result;
        asm volatile("operator_gt OPERAND1=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1) "
                     "OPERAND2=(data_itemoflist LIST=\"__scl_memory\" INDEX=%2)"
                     : "=r"(result) : "r"(left.address()), "r"(right.address()) : "memory");
        return result;
    }
    friend bool operator!=(const var& a, const var& b) noexcept { return !(a == b); }
    friend bool operator<=(const var& a, const var& b) noexcept { return !(a > b); }
    friend bool operator>=(const var& a, const var& b) noexcept { return !(a < b); }
    var operator+() const noexcept { return *this; }
    var operator-() const noexcept {
        var result(*this); result *= -1; return result;
    }
    var& operator++() noexcept { return *this += 1; }
    var& operator--() noexcept { return *this -= 1; }
    var operator++(int) noexcept { var old(*this); ++*this; return old; }
    var operator--(int) noexcept { var old(*this); --*this; return old; }
    friend void swap(var& a, var& b) noexcept { var old(a); a = b; b = old; }
    friend var abs(const var& value) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_mathop OPERATOR=\"abs\" NUM=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(result.address()), "r"(value.address()) : "memory");
        return result;
    }
    friend var floor(const var& value) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_mathop OPERATOR=\"floor\" NUM=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(result.address()), "r"(value.address()) : "memory");
        return result;
    }
    friend var ceil(const var& value) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_mathop OPERATOR=\"ceiling\" NUM=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(result.address()), "r"(value.address()) : "memory");
        return result;
    }
    friend var sqrt(const var& value) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_mathop OPERATOR=\"sqrt\" NUM=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(result.address()), "r"(value.address()) : "memory");
        return result;
    }
    friend var sin(const var& value) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_mathop OPERATOR=\"sin\" NUM=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(result.address()), "r"(value.address()) : "memory");
        return result;
    }
    friend var cos(const var& value) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_mathop OPERATOR=\"cos\" NUM=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(result.address()), "r"(value.address()) : "memory");
        return result;
    }
    friend var tan(const var& value) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_mathop OPERATOR=\"tan\" NUM=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(result.address()), "r"(value.address()) : "memory");
        return result;
    }
    friend var asin(const var& value) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_mathop OPERATOR=\"asin\" NUM=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(result.address()), "r"(value.address()) : "memory");
        return result;
    }
    friend var acos(const var& value) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_mathop OPERATOR=\"acos\" NUM=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(result.address()), "r"(value.address()) : "memory");
        return result;
    }
    friend var atan(const var& value) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_mathop OPERATOR=\"atan\" NUM=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(result.address()), "r"(value.address()) : "memory");
        return result;
    }
    friend var log(const var& value) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_mathop OPERATOR=\"ln\" NUM=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(result.address()), "r"(value.address()) : "memory");
        return result;
    }
    friend var log10(const var& value) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_mathop OPERATOR=\"log\" NUM=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(result.address()), "r"(value.address()) : "memory");
        return result;
    }
    friend var exp(const var& value) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_mathop OPERATOR=\"e ^\" NUM=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(result.address()), "r"(value.address()) : "memory");
        return result;
    }
    friend var exp10(const var& value) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_mathop OPERATOR=\"10 ^\" NUM=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(result.address()), "r"(value.address()) : "memory");
        return result;
    }
    friend var round(const var& value) noexcept {
        var result(uninitialized{});
        asm volatile("data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM="
                     "(operator_round NUM=(data_itemoflist LIST=\"__scl_memory\" INDEX=%1))"
                     : : "r"(result.address()), "r"(value.address()) : "memory");
        return result;
    }
};
static_assert(sizeof(var) == 1 && alignof(var) == 1, "var must reserve exactly one cell");
static_assert(!std::is_trivially_copyable<var>::value, "var must not use byte copies");
// Namespace declarations make both ADL (sqrt(x)) and scratch::sqrt(x) available.
inline var abs(const var&) noexcept;
inline var floor(const var&) noexcept;
inline var ceil(const var&) noexcept;
inline var sqrt(const var&) noexcept;
inline var sin(const var&) noexcept;
inline var cos(const var&) noexcept;
inline var tan(const var&) noexcept;
inline var asin(const var&) noexcept;
inline var acos(const var&) noexcept;
inline var atan(const var&) noexcept;
inline var log(const var&) noexcept;
inline var log10(const var&) noexcept;
inline var exp(const var&) noexcept;
inline var exp10(const var&) noexcept;
inline var round(const var&) noexcept;
} // namespace scratch
