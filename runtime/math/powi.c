#include <stdint.h>

/* Preserve integer parity beyond the binary64 significand, including INT64_MIN. */
double powi(double base, int64_t exponent) {
    uint64_t n = exponent;
    if (exponent < 0) {
        n = 0 - n;
        base = 1.0 / base;
    }
    double result = 1;
    while (n) {
        if (n & 1) result *= base;
        n >>= 1;
        if (n) base *= base;
    }
    return result;
}

double pow(double, double);
double exp10(double x) { return pow(10.0, x); }

#include <math.h>

/* LLVM frexp/modf return aggregate values, while C writes a second result. */
double fraction(double x) { int e; return frexp(x, &e); }
int exponent(double x) { int e=0; frexp(x, &e); return e; }
double fractional_part(double x) { double i; return modf(x, &i); }
double integral_part(double x) { double i; modf(x, &i); return i; }
double __lgamma_r(double, int *);
double lgamma(double x) { int sign; return __lgamma_r(x, &sign); }
