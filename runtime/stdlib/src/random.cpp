#include <random>
#include <cstdlib>
#include <stdexcept>

namespace { unsigned state=1; }
extern "C" void srand(unsigned seed) { state=seed; }
extern "C" int rand() {
    state=state*1664525u+1013904223u;
    return int(state>>1);
}

_LIBCPP_BEGIN_NAMESPACE_STD
random_device::random_device(const string& token) {
    if (token!="/dev/urandom" && token!="default" && !token.empty())
        std::__throw_runtime_error("unsupported Scratch random_device token");
}
random_device::~random_device() = default;
random_device::result_type random_device::operator()() {
    unsigned value;
    asm volatile("operator_random FROM=0 TO=4294967295" : "=r"(value));
    return value;
}
// Scratch's random reporter offers no guaranteed entropy.
double random_device::entropy() const noexcept { return 0; }
_LIBCPP_END_NAMESPACE_STD
