#include <math.h>
#include <limits.h>
#include <errno.h>

static_assert(sizeof(long double) == sizeof(double));
extern "C" {
// Use the same private musl functions as LLVM math intrinsics. The linker
// discovers these dependencies only after pruning the SDK.
#define UNARY(name) \
double __sclr_math_##name(double); \
double name(double x) { return __sclr_math_##name(x); } \
float name##f(float x) { return name(x); } \
long double name##l(long double x) { return name(x); }
#define BINARY(name) \
double __sclr_math_##name(double,double); \
double name(double x,double y) { return __sclr_math_##name(x,y); } \
float name##f(float x,float y) { return name(x,y); } \
long double name##l(long double x,long double y) { return name(x,y); }
UNARY(sin) UNARY(cos) UNARY(tan) UNARY(asin) UNARY(acos) UNARY(atan)
UNARY(sinh) UNARY(cosh) UNARY(tanh) UNARY(asinh) UNARY(acosh) UNARY(atanh)
UNARY(exp) UNARY(exp2) UNARY(expm1) UNARY(log) UNARY(log2) UNARY(log10) UNARY(log1p)
// libc++'s binomial_distribution calls the reentrant gamma function.
double __sclr_math___lgamma_r(double,int*);
double lgamma_r(double x,int* sign) { return __sclr_math___lgamma_r(x,sign); }
UNARY(cbrt) UNARY(erf) UNARY(erfc) UNARY(tgamma) UNARY(lgamma)
BINARY(atan2) BINARY(pow) BINARY(hypot) BINARY(fmod)
#undef UNARY
#undef BINARY

double __sclr_math_nextafter(double,double);
float __sclr_math_nextafterf(float,float);
double nextafter(double x,double y) { return __sclr_math_nextafter(x,y); }
float nextafterf(float x,float y) { return __sclr_math_nextafterf(x,y); }
long double nextafterl(long double x,long double y) { return nextafter(x,y); }
float nexttowardf(float x,long double y) {
    if (__builtin_isnan(y) || x == y) return y;
    return nextafterf(x,x < y ? INFINITY : -INFINITY);
}

double __sclr_math_scalbn(double,int);
double __sclr_math_remquo(double,double,int*);
double __sclr_math_frexp(double,int*);
double __sclr_math_modf(double,double*);
static int exponent_of(double x) {
    if (x == 0 || __builtin_isnan(x)) { errno=EDOM; return FP_ILOGB0; }
    if (__builtin_isinf(x)) { errno=EDOM; return INT_MAX; }
    int n;
    __sclr_math_frexp(x,&n);
    return n-1;
}

// Compiled with -fno-math-errno so these builtins lower to LLVM operations,
// never to a recursive call to their own C entry point.
#define PRECISION(T,S) \
T sqrt##S(T x) { if(x<0)errno=EDOM; return __builtin_sqrt##S(x); } \
T fabs##S(T x) { return __builtin_fabs##S(x); } \
T copysign##S(T x,T y) { return __builtin_copysign##S(x,y); } \
T fma##S(T x,T y,T z) { return __builtin_fma##S(x,y,z); } \
T fmin##S(T x,T y) { return __builtin_fmin##S(x,y); } \
T fmax##S(T x,T y) { return __builtin_fmax##S(x,y); } \
T fdim##S(T x,T y) { return x<=y ? 0 : x-y; } \
T floor##S(T x) { return __builtin_floor##S(x); } \
T ceil##S(T x) { return __builtin_ceil##S(x); } \
T round##S(T x) { return __builtin_round##S(x); } \
T trunc##S(T x) { return __builtin_trunc##S(x); } \
T rint##S(T x) { return __builtin_rint##S(x); } \
T nearbyint##S(T x) { return rint##S(x); } \
long lround##S(T x) { return (long)round##S(x); } \
long long llround##S(T x) { return (long long)round##S(x); } \
long lrint##S(T x) { return (long)rint##S(x); } \
long long llrint##S(T x) { return (long long)rint##S(x); } \
T nan##S(const char*) { return NAN; } \
T scalbn##S(T x,int n) { return __sclr_math_scalbn(x,n); } \
T ldexp##S(T x,int n) { return scalbn##S(x,n); } \
T scalbln##S(T x,long n) { return scalbn##S(x,n>INT_MAX ? INT_MAX : n<INT_MIN ? INT_MIN : (int)n); } \
T frexp##S(T x,int* e) { *e=0; return __sclr_math_frexp(x,e); } \
T modf##S(T x,T* i) { double whole; double part=__sclr_math_modf(x,&whole); *i=whole; return part; } \
int ilogb##S(T x) { return exponent_of(x); } \
T logb##S(T x) { return x==0 ? -INFINITY : __builtin_isfinite(x) ? (T)exponent_of(x) : fabs##S(x); } \
T remquo##S(T x,T y,int* q) { return __sclr_math_remquo(x,y,q); } \
T remainder##S(T x,T y) { int q; return remquo##S(x,y,&q); }
PRECISION(double,)
PRECISION(float,f)
PRECISION(long double,l)
#undef PRECISION
double nexttoward(double x,long double y) { return nextafter(x,y); }
long double nexttowardl(long double x,long double y) { return nextafter(x,y); }
}
