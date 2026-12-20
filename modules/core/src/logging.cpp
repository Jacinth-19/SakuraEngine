#include "sakura/core/logging.hpp"

#include <utility>

#include <spdlog/common.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/stdout_color_sinks.h>

namespace sakura::core {
namespace {

spdlog::level::level_enum to_spdlog_level(LogLevel level) noexcept {
  switch (level) {
    case LogLevel::trace:
      return spdlog::level::trace;
    case LogLevel::debug:
      return spdlog::level::debug;
    case LogLevel::info:
      return spdlog::level::info;
    case LogLevel::warn:
      return spdlog::level::warn;
    case LogLevel::err:
      return spdlog::level::err;
    case LogLevel::critical:
      return spdlog::level::critical;
    case LogLevel::off:
      return spdlog::level::off;
  }
  return spdlog::level::off;
}

}  // namespace

const char* to_string(LogLevel level) noexcept {
  switch (level) {
    case LogLevel::trace:
      return "trace";
    case LogLevel::debug:
      return "debug";
    case LogLevel::info:
      return "info";
    case LogLevel::warn:
      return "warning";
    case LogLevel::err:
      return "error";
    case LogLevel::critical:
      return "critical";
    case LogLevel::off:
      return "off";
  }
  return "unknown";
}

struct Logger::Impl {
  Impl(std::string name, LogLevel initial_level) : level(initial_level) {
    auto sink = std::make_shared<spdlog::sinks::stderr_color_sink_mt>();
    logger = std::make_shared<spdlog::logger>(std::move(name), std::move(sink));
    logger->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%n] [%l] %v");
    logger->set_level(to_spdlog_level(initial_level));
    logger->flush_on(spdlog::level::warn);
  }

  std::shared_ptr<spdlog::logger> logger;
  LogLevel level;
};

Logger::Logger(std::string name, LogLevel level) : impl_(std::make_unique<Impl>(std::move(name), level)) {}
Logger::~Logger() = default;
Logger::Logger(Logger&&) noexcept = default;
Logger& Logger::operator=(Logger&&) noexcept = default;

void Logger::set_level(LogLevel level) noexcept {
  impl_->level = level;
  impl_->logger->set_level(to_spdlog_level(level));
}

LogLevel Logger::level() const noexcept {
  return impl_->level;
}

void Logger::log(LogLevel level, const std::string& message) {
  if (level == LogLevel::off) {
    return;
  }
  impl_->logger->log(to_spdlog_level(level), message);
}

void Logger::trace(const std::string& message) {
  log(LogLevel::trace, message);
}

void Logger::debug(const std::string& message) {
  log(LogLevel::debug, message);
}

void Logger::info(const std::string& message) {
  log(LogLevel::info, message);
}

void Logger::warn(const std::string& message) {
  log(LogLevel::warn, message);
}

void Logger::error(const std::string& message) {
  log(LogLevel::err, message);
}

void Logger::critical(const std::string& message) {
  log(LogLevel::critical, message);
}

void Logger::flush() {
  impl_->logger->flush();
}

}  // namespace sakura::core
