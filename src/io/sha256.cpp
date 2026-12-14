#include "microsim/io/sha256.hpp"

#include <algorithm>
#include <bit>
#include <fstream>
#include <vector>

namespace microsim::io {

namespace {

constexpr std::array<std::uint32_t, 64> kK{
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

constexpr std::array<std::uint32_t, 8> kInit{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                             0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

}  // namespace

Sha256::Sha256() noexcept : h_{kInit} {}

void Sha256::block(const std::uint8_t* p) noexcept {
    std::array<std::uint32_t, 64> w{};
    for (std::size_t i = 0; i < 16; ++i) {
        w[i] = (std::uint32_t{p[4 * i]} << 24U) | (std::uint32_t{p[4 * i + 1]} << 16U) |
               (std::uint32_t{p[4 * i + 2]} << 8U) | std::uint32_t{p[4 * i + 3]};
    }
    for (std::size_t i = 16; i < 64; ++i) {
        const std::uint32_t s0 = std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3U);
        const std::uint32_t s1 = std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10U);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4], f = h_[5], g = h_[6], h = h_[7];
    for (std::size_t i = 0; i < 64; ++i) {
        const std::uint32_t s1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
        const std::uint32_t ch = (e & f) ^ (~e & g);
        const std::uint32_t t1 = h + s1 + ch + kK[i] + w[i];
        const std::uint32_t s0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
        const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        const std::uint32_t t2 = s0 + maj;
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    h_[0] += a;
    h_[1] += b;
    h_[2] += c;
    h_[3] += d;
    h_[4] += e;
    h_[5] += f;
    h_[6] += g;
    h_[7] += h;
}

void Sha256::update(std::span<const std::byte> data) noexcept {
    bytes_ += data.size();
    std::size_t i = 0;
    while (i < data.size()) {
        const std::size_t n = std::min(data.size() - i, buf_.size() - used_);
        for (std::size_t j = 0; j < n; ++j) {
            buf_[used_ + j] = static_cast<std::uint8_t>(data[i + j]);
        }
        used_ += n;
        i += n;
        if (used_ == buf_.size()) {
            block(buf_.data());
            used_ = 0;
        }
    }
}

void Sha256::update(std::string_view text) noexcept {
    update(std::as_bytes(std::span{text.data(), text.size()}));
}

std::array<std::uint8_t, 32> Sha256::finish() noexcept {
    const std::uint64_t bits = bytes_ * 8U;
    buf_[used_++] = 0x80;
    if (used_ > 56) {
        std::fill(buf_.begin() + static_cast<std::ptrdiff_t>(used_), buf_.end(), std::uint8_t{0});
        block(buf_.data());
        used_ = 0;
    }
    std::fill(buf_.begin() + static_cast<std::ptrdiff_t>(used_), buf_.begin() + 56, std::uint8_t{0});
    for (std::size_t i = 0; i < 8; ++i) {
        buf_[56 + i] = static_cast<std::uint8_t>(bits >> (56U - 8U * i));
    }
    block(buf_.data());
    std::array<std::uint8_t, 32> out{};
    for (std::size_t i = 0; i < 8; ++i) {
        for (std::size_t j = 0; j < 4; ++j) {
            out[4 * i + j] = static_cast<std::uint8_t>(h_[i] >> (24U - 8U * j));
        }
    }
    return out;
}

std::string to_hex(std::span<const std::uint8_t> digest) {
    static constexpr std::string_view kDigits = "0123456789abcdef";
    std::string s;
    s.reserve(2 * digest.size());
    for (const std::uint8_t b : digest) {
        s.push_back(kDigits[b >> 4U]);
        s.push_back(kDigits[b & 0xFU]);
    }
    return s;
}

std::string sha256_hex(std::string_view text) {
    Sha256 h;
    h.update(text);
    return to_hex(h.finish());
}

std::expected<std::string, std::error_code> sha256_file(const std::filesystem::path& file) {
    std::ifstream in{file, std::ios::binary};
    if (!in) {
        return std::unexpected(std::make_error_code(std::errc::no_such_file_or_directory));
    }
    Sha256 h;
    std::vector<char> buf(1U << 16U);
    while (in) {
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        const auto n = static_cast<std::size_t>(in.gcount());
        h.update(std::string_view{buf.data(), n});
    }
    if (in.bad()) {
        return std::unexpected(std::make_error_code(std::errc::io_error));
    }
    return to_hex(h.finish());
}

}  // namespace microsim::io
