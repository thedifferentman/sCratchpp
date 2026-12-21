#ifndef SCRATCH_MATH_H
#define SCRATCH_MATH_H
#define FP_NAN 0
#define FP_INFINITE 1
#define FP_ZERO 2
#define FP_SUBNORMAL 3
#define FP_NORMAL 4
#define FP_ILOGB0 (-2147483647-1)
#define FP_ILOGBNAN (-2147483647-1)
#define HUGE_VAL (__builtin_huge_val())
#define HUGE_VALF (__builtin_huge_valf())
#define HUGE_VALL (__builtin_huge_vall())
#define INFINITY (__builtin_inff())
#define NAN (__builtin_nanf(""))
#define MATH_ERRNO 1
#define MATH_ERREXCEPT 2
#define math_errhandling 0
typedef double double_t;
typedef float float_t;
#ifdef __cplusplus
extern "C" {
#else
#define isfinite __builtin_isfinite
#define isinf __builtin_isinf
#define isnan __builtin_isnan
#define isnormal __builtin_isnormal
#define signbit __builtin_signbit
#define fpclassify(x) __builtin_fpclassify(FP_NAN,FP_INFINITE,FP_NORMAL,FP_SUBNORMAL,FP_ZERO,(x))
#define isgreater __builtin_isgreater
#define isgreaterequal __builtin_isgreaterequal
#define isless __builtin_isless
#define islessequal __builtin_islessequal
#define islessgreater __builtin_islessgreater
#define isunordered __builtin_isunordered
#endif

#define SCRATCH_LIBM(T,S) \
T sin##S(T); T cos##S(T); T tan##S(T); T asin##S(T); T acos##S(T); T atan##S(T); T atan2##S(T,T); \
T sinh##S(T); T cosh##S(T); T tanh##S(T); T asinh##S(T); T acosh##S(T); T atanh##S(T); \
T exp##S(T); T exp2##S(T); T expm1##S(T); T log##S(T); T log2##S(T); T log10##S(T); T log1p##S(T); \
T sqrt##S(T); T cbrt##S(T); T pow##S(T,T); T hypot##S(T,T); T fabs##S(T); T copysign##S(T,T); \
T fmod##S(T,T); T remainder##S(T,T); T remquo##S(T,T,int*); T fma##S(T,T,T); \
T fmin##S(T,T); T fmax##S(T,T); T fdim##S(T,T); T nextafter##S(T,T); T nexttoward##S(T,long double); \
T frexp##S(T,int*); T ldexp##S(T,int); T modf##S(T,T*); T scalbn##S(T,int); T scalbln##S(T,long); \
int ilogb##S(T); T logb##S(T); T floor##S(T); T ceil##S(T); T trunc##S(T); T round##S(T); \
T nearbyint##S(T); T rint##S(T); long lround##S(T); long long llround##S(T); \
long lrint##S(T); long long llrint##S(T); T nan##S(const char*); \
T erf##S(T); T erfc##S(T); T tgamma##S(T); T lgamma##S(T);
SCRATCH_LIBM(double,)
SCRATCH_LIBM(float,f)
SCRATCH_LIBM(long double,l)
#undef SCRATCH_LIBM
#ifdef __cplusplus
}
#endif
#endif
