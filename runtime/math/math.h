#pragma once
/* Minimal freestanding declarations for the pinned musl translation units.
 * Only explicit Clang builtins are allowed to become LLVM math intrinsics. */
typedef double double_t;
typedef float float_t;
#define isnan __builtin_isnan
#define fabs __builtin_fabs
#define sqrt __builtin_sqrt
#define floor __builtin_floor
double exp(double);
double expm1(double);
double atan(double);
double scalbn(double, int);
#define isfinite __builtin_isfinite
#define signbit __builtin_signbit
#define FP_ILOGB0 (-2147483647-1)
#define FP_ILOGBNAN (-2147483647-1)
double log(double);
double log1p(double);
double pow(double, double);
double frexp(double, int *);
double modf(double, double *);
