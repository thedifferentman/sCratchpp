#include "archive.hpp"
#include "scratch/common.hpp"
#include <limits>
#include <ostream>
#ifdef SCRATCH_WITH_ZLIB
#include <zlib.h>
#endif

namespace scratch::archive {
std::uint32_t checksum(const std::string& data) {
#ifdef SCRATCH_WITH_ZLIB
    return static_cast<std::uint32_t>(::crc32_z(0, reinterpret_cast<const Bytef*>(data.data()), data.size()));
#else
    std::uint32_t crc = 0xffffffffu;
    for (unsigned char byte : data) {
        crc ^= byte;
        for (unsigned bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
#endif
}
namespace {
// ZIP method 8 stores a raw DEFLATE stream, without a zlib header or trailer.
// Only keep the compressed member when it actually saves space.
std::string compressed_member(const std::string& input) {
#ifdef SCRATCH_WITH_ZLIB
    if (input.size() < 128) return {};
    z_stream stream{};
    if (deflateInit2(&stream, Z_BEST_SPEED, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        throw Error("Could not initialize SB3 compression");
    struct Cleanup {
        z_stream* stream;
        ~Cleanup() { deflateEnd(stream); }
    } cleanup{&stream};
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(input.data()));
    stream.avail_in = static_cast<uInt>(input.size());
    std::string result;
    Bytef chunk[65536];
    for (;;) {
        stream.next_out = chunk;
        stream.avail_out = sizeof(chunk);
        const int status = deflate(&stream, Z_FINISH);
        if (status != Z_OK && status != Z_STREAM_END) throw Error("Failed to compress SB3 member");
        result.append(reinterpret_cast<const char*>(chunk), sizeof(chunk) - stream.avail_out);
        if (result.size() >= input.size()) return {};
        if (status == Z_STREAM_END) return result;
    }
#else
    (void)input;
    return {};
#endif
}

void le16(std::ostream& out, std::uint16_t value) {
    out.put(static_cast<char>(value & 255)); out.put(static_cast<char>(value >> 8));
}
void le32(std::ostream& out, std::uint32_t value) {
    le16(out, static_cast<std::uint16_t>(value)); le16(out, static_cast<std::uint16_t>(value >> 16));
}
std::uint32_t zip_position(std::ostream& out) {
    const auto position = out.tellp();
    if (position < 0 || static_cast<std::uint64_t>(position) > std::numeric_limits<std::uint32_t>::max())
        throw Error("SB3 archive exceeds the supported ZIP32 size");
    return static_cast<std::uint32_t>(position);
}
} // namespace

void write_zip(std::ostream& out, const Members& files, bool compress) {
    struct Entry { std::string name; std::uint32_t size; std::uint32_t crc; std::uint32_t offset, packed_size; std::uint16_t method; };
    std::vector<Entry> entries;
    if (files.size() > 65535) throw Error("Too many files for ZIP32 archive");
    for (const auto& file : files) {
        if (file.first.size() > 65535 || file.second.size() > std::numeric_limits<std::uint32_t>::max())
            throw Error("SB3 member exceeds the supported ZIP32 size");
        const auto packed = compress ? compressed_member(file.second) : std::string{};
        const auto& payload = packed.empty() ? file.second : packed;
        Entry entry{file.first, static_cast<std::uint32_t>(file.second.size()), checksum(file.second),
                    zip_position(out), static_cast<std::uint32_t>(payload.size()),
                    static_cast<std::uint16_t>(packed.empty() ? 0 : 8)};
        entries.push_back(entry);
        le32(out, 0x04034b50); le16(out, 20); le16(out, 0x0800); le16(out, entry.method); // UTF-8
        le16(out, 0); le16(out, 33); // Fixed 1980-01-01 timestamp makes archives deterministic.
        le32(out, entry.crc); le32(out, entry.packed_size); le32(out, entry.size);
        le16(out, static_cast<std::uint16_t>(entry.name.size())); le16(out, 0);
        out.write(entry.name.data(), static_cast<std::streamsize>(entry.name.size()));
        out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
    }
    const auto central_start = zip_position(out);
    for (const auto& entry : entries) {
        le32(out, 0x02014b50); le16(out, 20); le16(out, 20); le16(out, 0x0800); le16(out, entry.method);
        le16(out, 0); le16(out, 33); le32(out, entry.crc); le32(out, entry.packed_size); le32(out, entry.size);
        le16(out, static_cast<std::uint16_t>(entry.name.size())); le16(out, 0); le16(out, 0);
        le16(out, 0); le16(out, 0); le32(out, 0); le32(out, entry.offset);
        out.write(entry.name.data(), static_cast<std::streamsize>(entry.name.size()));
    }
    const auto central_size = zip_position(out) - central_start;
    le32(out, 0x06054b50); le16(out, 0); le16(out, 0);
    le16(out, static_cast<std::uint16_t>(entries.size())); le16(out, static_cast<std::uint16_t>(entries.size()));
    le32(out, central_size); le32(out, central_start); le16(out, 0);
    if (!out) throw Error("Failed to write SB3 archive");
}
} // namespace scratch::archive
