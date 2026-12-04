#include "sakura/engine/Sha1.hpp"

#include <cstring>

namespace sakura {
namespace {

inline std::uint32_t rotl(std::uint32_t value, int bits) noexcept {
    return (value << bits) | (value >> (32 - bits));
}

} // namespace

void Sha1::reset() noexcept {
    state_[0] = 0x67452301u;
    state_[1] = 0xEFCDAB89u;
    state_[2] = 0x98BADCFEu;
    state_[3] = 0x10325476u;
    state_[4] = 0xC3D2E1F0u;
    bitLength_ = 0;
    bufferFill_ = 0;
    std::memset(buffer_, 0, sizeof(buffer_));
}

void Sha1::processBlock(const std::uint8_t block[64]) noexcept {
    std::uint32_t w[80];
    for (int i = 0; i < 16; ++i) {
        w[i] = (static_cast<std::uint32_t>(block[i * 4 + 0]) << 24) |
               (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16) |
               (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8) |
               static_cast<std::uint32_t>(block[i * 4 + 3]);
    }
    for (int i = 16; i < 80; ++i) w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

    std::uint32_t a = state_[0];
    std::uint32_t b = state_[1];
    std::uint32_t c = state_[2];
    std::uint32_t d = state_[3];
    std::uint32_t e = state_[4];

    for (int i = 0; i < 80; ++i) {
        std::uint32_t f = 0;
        std::uint32_t k = 0;
        if (i < 20) {
            f = (b & c) | (~b & d);
            k = 0x5A827999u;
        } else if (i < 40) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1u;
        } else if (i < 60) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDCu;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6u;
        }
        const std::uint32_t temp = rotl(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = rotl(b, 30);
        b = a;
        a = temp;
    }

    state_[0] += a;
    state_[1] += b;
    state_[2] += c;
    state_[3] += d;
    state_[4] += e;
}

void Sha1::update(const void* data, std::size_t length) noexcept {
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    bitLength_ += static_cast<std::uint64_t>(length) * 8u;
    while (length > 0) {
        const std::size_t take = (length < 64u - bufferFill_) ? length : 64u - bufferFill_;
        std::memcpy(buffer_ + bufferFill_, bytes, take);
        bufferFill_ += take;
        bytes += take;
        length -= take;
        if (bufferFill_ == 64u) {
            processBlock(buffer_);
            bufferFill_ = 0;
        }
    }
}

void Sha1::finish(std::uint8_t outDigest[20]) noexcept {
    const std::uint64_t storedBits = bitLength_;
    std::uint8_t pad = 0x80;
    update(&pad, 1);
    std::uint8_t zero = 0x00;
    while (bufferFill_ != 56u) update(&zero, 1);
    std::uint8_t lengthBytes[8];
    for (int i = 0; i < 8; ++i) {
        lengthBytes[7 - i] = static_cast<std::uint8_t>((storedBits >> (i * 8)) & 0xFFu);
    }
    update(lengthBytes, 8);
    // bitLength_ has been mutated by padding; restore it so callers can keep reading it.
    bitLength_ = storedBits;

    for (int i = 0; i < 5; ++i) {
        outDigest[i * 4 + 0] = static_cast<std::uint8_t>((state_[i] >> 24) & 0xFFu);
        outDigest[i * 4 + 1] = static_cast<std::uint8_t>((state_[i] >> 16) & 0xFFu);
        outDigest[i * 4 + 2] = static_cast<std::uint8_t>((state_[i] >> 8) & 0xFFu);
        outDigest[i * 4 + 3] = static_cast<std::uint8_t>((state_[i] >> 0) & 0xFFu);
    }
}

std::string sha1Hex(const void* data, std::size_t length) {
    Sha1 hasher;
    hasher.update(data, length);
    std::uint8_t digest[20];
    hasher.finish(digest);
    static const char* kHex = "0123456789abcdef";
    std::string out;
    out.reserve(40);
    for (std::uint8_t byte : digest) {
        out.push_back(kHex[byte >> 4]);
        out.push_back(kHex[byte & 0x0F]);
    }
    return out;
}

std::string sha1Hex(const std::string& text) {
    return sha1Hex(text.data(), text.size());
}

} // namespace sakura
