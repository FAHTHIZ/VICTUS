// SPDX-License-Identifier: Apache-2.0
#include "gamut/core/hash.hpp"

#include <array>
#include <chrono>
#include <mutex>
#include <random>

namespace gamut {

std::uint64_t fnv1a64(std::span<const std::uint8_t> bytes, std::uint64_t seed) noexcept {
    std::uint64_t h = seed;
    for (const auto b : bytes) {
        h ^= b;
        h *= 0x100000001b3ull;
    }
    return h;
}

std::string base64_encode(std::span<const std::uint8_t> in) {
    static constexpr char kTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < in.size(); i += 3) {
        const std::uint32_t b0 = in[i], b1 = i + 1 < in.size() ? in[i + 1] : 0u, b2 = i + 2 < in.size() ? in[i + 2] : 0u;
        const std::uint32_t v = (b0 << 16) | (b1 << 8) | b2;
        out += kTable[(v >> 18) & 63];
        out += kTable[(v >> 12) & 63];
        out += i + 1 < in.size() ? kTable[(v >> 6) & 63] : '=';
        out += i + 2 < in.size() ? kTable[v & 63] : '=';
    }
    return out;
}

bool base64_decode(std::string_view in, std::vector<std::uint8_t>& out) {
    out.clear();
    while (!in.empty() && in.back() == '=') in.remove_suffix(1);
    if (in.size() % 4 == 1) return false;
    auto value = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    out.reserve(in.size() / 4 * 3 + 2);
    std::uint32_t acc = 0;
    int bits = 0;
    for (const char c : in) {
        const int v = value(c);
        if (v < 0) return false;
        acc = (acc << 6) | static_cast<std::uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<std::uint8_t>((acc >> bits) & 0xFFu));
        }
    }
    return true;
}

std::string Uuid::to_string() const {
    // 8-4-4-4-12 lower-case hex digits, most significant first (ADR-1101).
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out(36, '-');
    char* p = out.data();
    const auto put = [](char* dst, std::uint64_t v, int count) {
        for (int i = count - 1; i >= 0; --i) {
            dst[i] = kDigits[v & 0xFu];
            v >>= 4;
        }
    };
    put(p, hi >> 32, 8);
    put(p + 9, hi >> 16, 4);
    put(p + 14, hi, 4);
    put(p + 19, lo >> 48, 4);
    put(p + 24, lo, 12);
    return out;
}

namespace {
// Hex digit value for each byte, 0xFF for anything else.
constexpr auto kHexDigit = [] {
    std::array<std::uint8_t, 256> t{};
    for (auto& v : t) v = 0xFF;
    for (int c = '0'; c <= '9'; ++c) t[static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(c - '0');
    for (int c = 'a'; c <= 'f'; ++c) t[static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(c - 'a' + 10);
    for (int c = 'A'; c <= 'F'; ++c) t[static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(c - 'A' + 10);
    return t;
}();

// Accumulates `count` hex digits from `s` into `acc`; `bad` collects the 0xFF of any non-digit.
inline void hex_run(const char* s, int count, std::uint64_t& acc, std::uint8_t& bad) noexcept {
    for (int i = 0; i < count; ++i) {
        const std::uint8_t d = kHexDigit[static_cast<unsigned char>(s[i])];
        bad |= d;
        acc = (acc << 4) | (d & 0xFu);
    }
}
} // namespace

bool Uuid::parse(std::string_view text, Uuid& out) noexcept {
    if (text.size() != 36) return false;
    const char* s = text.data();
    if (s[8] != '-' || s[13] != '-' || s[18] != '-' || s[23] != '-') return false;
    std::uint64_t hi = 0, lo = 0;
    std::uint8_t bad = 0; // digits are <= 0xF, so any bit above means a non-hex byte
    hex_run(s, 8, hi, bad);
    hex_run(s + 9, 4, hi, bad);
    hex_run(s + 14, 4, hi, bad);
    hex_run(s + 19, 4, lo, bad);
    hex_run(s + 24, 12, lo, bad);
    if (bad & 0xF0u) return false;
    out = Uuid{hi, lo};
    return true;
}

Uuid Uuid::generate() {
    static std::mutex mutex;
    static std::mt19937_64 engine([] {
        std::random_device rd;
        std::seed_seq seq{rd(), rd(), rd(), rd(),
                          static_cast<unsigned>(std::chrono::high_resolution_clock::now().time_since_epoch().count())};
        return std::mt19937_64(seq);
    }());
    std::lock_guard lock(mutex);
    Uuid u{engine(), engine()};
    // RFC 9562 version 4, variant 1.
    u.hi = (u.hi & ~0xf000ull) | 0x4000ull;
    u.lo = (u.lo & ~(0xc000ull << 48)) | (0x8000ull << 48);
    return u;
}

} // namespace gamut
