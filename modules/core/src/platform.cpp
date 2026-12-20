#include "sakura/core/platform.hpp"

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace sakura::core {

Platform current_platform() noexcept {
#if defined(__ANDROID__)
  return Platform::android;
#elif defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
  return Platform::ios;
#elif defined(_WIN32)
  return Platform::windows;
#elif defined(__linux__)
  return Platform::linux;
#elif defined(__APPLE__)
  return Platform::macos;
#else
  return Platform::unknown;
#endif
}

const char* to_string(Platform platform) noexcept {
  switch (platform) {
    case Platform::windows:
      return "windows";
    case Platform::linux:
      return "linux";
    case Platform::macos:
      return "macos";
    case Platform::android:
      return "android";
    case Platform::ios:
      return "ios";
    case Platform::unknown:
      return "unknown";
  }
  return "unknown";
}

std::uint64_t process_id() noexcept {
#if defined(_WIN32)
  return static_cast<std::uint64_t>(GetCurrentProcessId());
#else
  return static_cast<std::uint64_t>(getpid());
#endif
}

}  // namespace sakura::core
