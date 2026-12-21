// Clang's complex arithmetic ABI. Keep the component arithmetic scalar so
// the implementation cannot lower to a recursive complex helper call.
#include <math.h>

namespace {
template<class T> struct Pair { T re, im; };
template<class T> T unit(T x) {
    return __builtin_copysign(__builtin_isinf(x) ? 1.0 : 0.0, x);
}
template<class T> T clean(T x) { return __builtin_isnan(x) ? unit(x) : x; }
template<class T> bool infinite(T a,T b) { return __builtin_isinf(a) || __builtin_isinf(b); }

template<class T> Pair<T> product(T a,T b,T c,T d) {
    T ac=a*c, bd=b*d, ad=a*d, bc=b*c;
    Pair<T> z{ac-bd,ad+bc};
    if (__builtin_isnan(z.re) && __builtin_isnan(z.im)) {
        bool left=infinite(a,b), right=infinite(c,d);
        if (left || right || infinite(ac,bd) || infinite(ad,bc)) {
            a=left?unit(a):clean(a); b=left?unit(b):clean(b);
            c=right?unit(c):clean(c); d=right?unit(d):clean(d);
            z={INFINITY*(a*c-b*d), INFINITY*(a*d+b*c)};
        }
    }
    return z;
}

template<class T> Pair<T> quotient(T a,T b,T c,T d) {
    if (c==0 && d==0) {
        T scale=__builtin_copysign(INFINITY,c);
        return {a*scale,b*scale};
    }
    if (infinite(c,d) && __builtin_isfinite(a) && __builtin_isfinite(b)) {
        c=unit(c); d=unit(d);
        return {T(0)*(a*c+b*d),T(0)*(b*c-a*d)};
    }
    if (infinite(a,b) && __builtin_isfinite(c) && __builtin_isfinite(d)) {
        a=unit(a); b=unit(b);
        return {INFINITY*(a*c+b*d),INFINITY*(b*c-a*d)};
    }
    // Normalize each pair independently, so squaring a large or tiny
    // denominator does not overflow or underflow.
    int e=0,f=0;
    frexp(fmax(fabs(a),fabs(b)),&e);
    frexp(fmax(fabs(c),fabs(d)),&f);
    a=ldexp(a,-e); b=ldexp(b,-e); c=ldexp(c,-f); d=ldexp(d,-f);
    T norm=c*c+d*d;
    return {T(ldexp((a*c+b*d)/norm,e-f)),T(ldexp((b*c-a*d)/norm,e-f))};
}
}
#define COMPLEX_ABI(T,NAME,FN) \
extern "C" T _Complex NAME(T a,T b,T c,T d) { \
    auto z=FN(a,b,c,d); T _Complex out; __real__ out=z.re; __imag__ out=z.im; return out; \
}
COMPLEX_ABI(double,__muldc3,product)
COMPLEX_ABI(float,__mulsc3,product)
COMPLEX_ABI(double,__divdc3,quotient)
COMPLEX_ABI(float,__divsc3,quotient)
