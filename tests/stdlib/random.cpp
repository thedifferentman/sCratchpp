#include <random>
#include <cstdlib>
#include <cmath>
int main() {
    int a=std::rand(), b=std::rand();
    std::srand(1);
    if (a!=std::rand() || b!=std::rand() || a==b) return 1;
    std::srand(0);
    int first=std::rand();
    std::random_device source;
    volatile unsigned sample=source();
    if (source.entropy()!=0 || first<0 || first>RAND_MAX) return 2;
    std::srand(0);
    if (first!=std::rand()) return 3;
    std::mt19937 g(17),h(17);
    std::normal_distribution<double> d,e;
    for (int i=0;i<4;++i) {
        double v=d(g);
        if (!std::isfinite(v) || e(h)!=v) return 4;
    }
    if (!(std::exponential_distribution<double>(1.0)(g)>=0)) return 5;
    int k=std::binomial_distribution<int>(44,0.7)(g);
    if (k<0 || k>44 || std::poisson_distribution<int>(10)(g)<0 ||
        !(std::gamma_distribution<double>(3)(g)>0)) return 6;
    return 0;
}
