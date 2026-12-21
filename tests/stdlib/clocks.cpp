#include <chrono>
#include <ctime>
#include <cstdint>
using namespace std::chrono;
int main() {
    static_assert(steady_clock::is_steady);
    auto start=steady_clock::now();
    auto cpu=std::clock();
    auto real=system_clock::now();
    // No yield inside this bounded loop. A cached VM timer stays frozen.
    bool advanced=false;
    for (int n=0;n<512;++n) {
        auto sample=steady_clock::now();
        if (sample<start) return 1;
        if (sample-start>=milliseconds(2)) { advanced=true; break; }
    }
    if (!advanced || std::clock()<=cpu || system_clock::now()<=real) return 2;
    std::time_t t;
    if (std::time(&t)!=t || t<1577836800 || system_clock::to_time_t(real)>t) return 3;
    if (system_clock::to_time_t(system_clock::from_time_t(t))!=t) return 4;
    std::timespec s{};
    if (std::timespec_get(&s,TIME_UTC)!=TIME_UTC || s.tv_sec<t || s.tv_nsec<0 ||
        s.tv_nsec>=1000000000 || s.tv_nsec%1000000!=0 || std::timespec_get(&s,0)!=0) return 5;
    return 0;
}
