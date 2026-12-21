#ifdef USE_NATIVE_VAR
#include <var.hpp>
using number = scratch::var;
#else
using number = double;
#endif
int main() {
    number value = 0;
    const number step = 0.25;
    int count;
    // Runtime value prevents Clang from replacing the complete workload with a constant.
    asm volatile("operator_add NUM1=2048 NUM2=0" : "=r"(count));
    for (int i = 0; i < count; ++i) value += step;
    return static_cast<int>(value);
}
