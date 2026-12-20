#pragma once

#include <chrono>
#include <cstdint>

namespace sakura::core {

enum class Platform {
  windows,
  linux,
  macos,
  android,
  ios,
  unknown,
};

Platform current_platform() noexcept;
const char* to_string(Platform platform) noexcept;
std::uint64_t process_id() noexcept;

using SteadyClock = std::chrono::steady_clock;

}  // namespace sakura::core
