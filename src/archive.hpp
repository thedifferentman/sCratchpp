#pragma once

#include <cstdint>
#include <iosfwd>
#include <string>
#include <utility>
#include <vector>

namespace scratch::archive {
using Members = std::vector<std::pair<std::string, std::string>>;
std::uint32_t checksum(const std::string& data);
void write_zip(std::ostream& out, const Members& files, bool compress);
} // namespace scratch::archive
