#pragma once

#include <memory>
#include <string>

namespace sakura::core {

enum class LogLevel {
  trace,
  debug,
  info,
  warn,
  err,
  critical,
  off,
};

const char* to_string(LogLevel level) noexcept;

// A small owning wrapper around spdlog. The implementation is hidden so users
// of SakuraCore do not need to manage logger sinks or global logger state.
class Logger {
 public:
  explicit Logger(std::string name = "sakura", LogLevel level = LogLevel::info);
  ~Logger();

  Logger(const Logger&) = delete;
  Logger& operator=(const Logger&) = delete;
  Logger(Logger&&) noexcept;
  Logger& operator=(Logger&&) noexcept;

  void set_level(LogLevel level) noexcept;
  LogLevel level() const noexcept;

  void log(LogLevel level, const std::string& message);
  void trace(const std::string& message);
  void debug(const std::string& message);
  void info(const std::string& message);
  void warn(const std::string& message);
  void error(const std::string& message);
  void critical(const std::string& message);
  void flush();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace sakura::core
