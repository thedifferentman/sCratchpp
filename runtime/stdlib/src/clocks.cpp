#include <chrono>
#include <ctime>
#include <stdint.h>

namespace {
// The VM refreshes daysSince2000 on every read, even inside a warp loop.
// Round once before splitting the same sample across the two i32 outputs.
long sample_ms(bool elapsed) {
    if (elapsed) {
        asm volatile(
          "data_setvariableto VARIABLE=\"__scrpp_sample_ms\" VALUE=(operator_round NUM="
          "(operator_multiply NUM1=86400000 NUM2=(operator_subtract NUM1=(sensing_dayssince2000) "
          "NUM2=(data_variable VARIABLE=\"__scrpp_start_days\"))))" ::: "memory");
    } else {
        asm volatile(
          "data_setvariableto VARIABLE=\"__scrpp_sample_ms\" VALUE=(operator_round NUM="
          "(operator_multiply NUM1=86400000 NUM2=(sensing_dayssince2000)))" ::: "memory");
    }
    int high;
    unsigned low;
    asm volatile("operator_mathop OPERATOR=\"floor\" NUM=(operator_divide "
                 "NUM1=(data_variable VARIABLE=\"__scrpp_sample_ms\") NUM2=65536)" : "=r"(high) :: "memory");
    asm volatile("operator_mod NUM1=(data_variable VARIABLE=\"__scrpp_sample_ms\") NUM2=65536"
                 : "=r"(low) :: "memory");
    return long(high)*65536 + low;
}

long unix_ms() { return sample_ms(false) + 946684800000L; }

long elapsed_ms() {
    static long previous;
    long now = sample_ms(true);
    if (now > previous) previous = now;
    return previous;
}
}

extern "C" clock_t clock() { return elapsed_ms() * (CLOCKS_PER_SEC/1000); }
extern "C" time_t time(time_t* result) {
    time_t t = unix_ms()/1000;
    if (result) *result=t;
    return t;
}
extern "C" int timespec_get(timespec* t, int base) {
    if (base!=TIME_UTC) return 0;
    long ms=unix_ms();
    t->tv_sec=ms/1000;
    long part=ms%1000;
    if (part<0) { part+=1000; --t->tv_sec; }
    t->tv_nsec=part*1000000;
    return base;
}

_LIBCPP_BEGIN_NAMESPACE_STD
namespace chrono {
system_clock::time_point system_clock::now() noexcept { return time_point(milliseconds(unix_ms())); }
time_t system_clock::to_time_t(const time_point& p) noexcept {
    return duration_cast<seconds>(p.time_since_epoch()).count();
}
system_clock::time_point system_clock::from_time_t(time_t t) noexcept { return time_point(seconds(t)); }
steady_clock::time_point steady_clock::now() noexcept { return time_point(milliseconds(elapsed_ms())); }
}
_LIBCPP_END_NAMESPACE_STD
