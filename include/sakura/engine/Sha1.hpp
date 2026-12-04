// SakuraEngine -- SHA-1 digest (FIPS 180-1).
//
// Defold names every resource inside a LiveUpdate archive after its SHA-1 digest
// (`game.graph.json` -> "hexDigest"), so the bundler needs the same algorithm to emit
// interchangeable content manifests. SHA-1 is used here purely as a content address,
// never for authentication.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace sakura {

class Sha1 {
public:
    Sha1() { reset(); }

    void reset() noexcept;
    void update(const void* data, std::size_t length) noexcept;
    // Finalises and returns the 20-byte digest. The object must be reset before reuse.
    void finish(std::uint8_t outDigest[20]) noexcept;

private:
    void processBlock(const std::uint8_t block[64]) noexcept;

    std::uint32_t state_[5]{};
    std::uint64_t bitLength_{0};
    std::uint8_t buffer_[64]{};
    std::size_t bufferFill_{0};
};

// Lowercase hex, 40 characters -- the form Defold writes into resource graphs.
std::string sha1Hex(const void* data, std::size_t length);
std::string sha1Hex(const std::string& text);

} // namespace sakura
