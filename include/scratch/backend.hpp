#pragma once
#include "blocks.hpp"
namespace scratch {
enum class NumericMode { Strict, Fast, Ultra };
struct BackendOptions {
    unsigned memory_size = 65536;
    bool debug = true;
    std::vector<std::string> program_args;
    bool debug_info = false;
    NumericMode integer_mode = NumericMode::Strict, float_mode = NumericMode::Strict;
};
Project compile(const Json& module, const BackendOptions& options = {});
}
