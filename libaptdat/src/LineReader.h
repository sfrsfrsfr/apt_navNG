#pragma once

// Fast line-by-line reading of large text files (apt.dat is ~380 MB).
// Internal header; not part of the public libaptdat API.

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <vector>

namespace aptdat::detail {

inline constexpr std::size_t kDefaultChunkSize = std::size_t{4} << 20;

struct ReadOptions {
    std::uint64_t startOffset = 0;               // byte offset to start reading at
    std::size_t   chunkSize = kDefaultChunkSize; // read buffer size (grows for long lines)
};

// Calls fn(std::string_view line, std::uint64_t offset) for each line of the
// file. `line` has no '\n' / '\r\n'; `offset` is the byte offset of its first
// character. fn returns false to stop early.
// Returns false if the file could not be opened or startOffset is past its end.
template <typename Fn>
bool forEachLine(const std::filesystem::path &file, Fn &&fn, ReadOptions opt = {})
{
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return false;
    }
    if (opt.startOffset > 0) {
        in.seekg(0, std::ios::end);
        const auto size = static_cast<std::uint64_t>(in.tellg());
        if (!in || opt.startOffset > size) {
            return false;
        }
        in.seekg(static_cast<std::streamoff>(opt.startOffset));
    }

    std::vector<char> buf(opt.chunkSize > 0 ? opt.chunkSize : 1);
    std::size_t   carry = 0;               // bytes of an unfinished line at buf[0]
    std::uint64_t base  = opt.startOffset; // file offset of buf[0]

    auto emit = [&fn](const char *p, std::size_t len, std::uint64_t offset) {
        if (len > 0 && p[len - 1] == '\r') {
            --len;
        }
        return fn(std::string_view(p, len), offset);
    };

    for (;;) {
        if (carry == buf.size()) {
            buf.resize(buf.size() * 2); // line longer than the buffer
        }
        in.read(buf.data() + carry, static_cast<std::streamsize>(buf.size() - carry));
        const auto got = static_cast<std::size_t>(in.gcount());
        const std::size_t end = carry + got;

        std::size_t pos = 0;
        while (pos < end) {
            const void *nl = std::memchr(buf.data() + pos, '\n', end - pos);
            if (!nl) {
                break;
            }
            const auto len = static_cast<std::size_t>(static_cast<const char *>(nl) - (buf.data() + pos));
            if (!emit(buf.data() + pos, len, base + pos)) {
                return true;
            }
            pos += len + 1;
        }

        if (got == 0) {
            if (pos < end) {
                emit(buf.data() + pos, end - pos, base + pos); // last line without '\n'
            }
            return true;
        }

        carry = end - pos;
        std::memmove(buf.data(), buf.data() + pos, carry);
        base += pos;
    }
}

} // namespace aptdat::detail
