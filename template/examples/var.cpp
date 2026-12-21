// Add var = "0.1.0" under [dependencies] in sCrpp.toml.
#include <var.hpp>
#include <vector>
using scratch::var;

int main() {
    var position = 0;
    const var step = 0.25;
    for (int i = 0; i < 100; ++i) position += step;
    std::vector<var> samples{position, position * 2};
    // Native operations until the final conversion. exit_code should be 50.
    return samples.back().to_int();
}
