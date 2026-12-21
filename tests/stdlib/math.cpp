#include <cmath>
#include <complex>
#include <limits>
volatile double input=2.25;
static bool near(double a,double b) { return std::abs(a-b)<1e-12; }
int main() {
    double x=input,y=x-2;
    if (std::sqrt(x)!=1.5 || std::sqrt(float(x))!=1.5f || std::sqrt((long double)x)!=1.5L) return 1;
    if (std::hypot(3.0,x)!=3.75 || std::pow(x,2)!=5.0625 || std::fmod(x,1.)!=0.25) return 2;
    if (!near(std::sin(y),0.24740395925452294) || !near(std::atan2(y,y),0.7853981633974483)) return 3;
    if (!near(std::exp(std::log(x)),x) || !near(std::log2(y),-2)) return 4;
    double i; int e;
    if (std::frexp(x,&e)!=0.5625 || e!=2 || std::ldexp(0.5625,e)!=x) return 5;
    if (std::modf(-x,&i)!=-0.25 || i!=-2 || std::ilogb(x)!=1) return 6;
    if (std::lround(-x)!=-2 || std::nextafter(0.f,float(x))!=std::numeric_limits<float>::denorm_min()) return 7;
    if (!std::isnan(std::sqrt(-x)) || !std::signbit(std::copysign(0.,-x))) return 8;
    if (!near(std::erf(y),0.27632639016823693) || !near(std::cbrt(y*32),2)) return 9;
    int q;
    if (std::remquo(x,0.5,&q)!=0.25 || (q&7)!=4 || std::remainder(x,1.)!=0.25) return 10;
    std::complex<double> z(3,x), w(x,-3);
    if (std::abs(z)!=3.75 || z/w!=std::complex<double>(0,1)) return 11;
    if (z*z!=std::complex<double>(3.9375,13.5)) return 12;
    std::complex<float> f(1,float(y));
    if (f*f!=std::complex<float>(.9375f,.5f)) return 13;
    return 0;
}
