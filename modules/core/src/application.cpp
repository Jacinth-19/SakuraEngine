#include "sakura/core/application.hpp"

#include <chrono>
#include <stdexcept>
#include <utility>

#include "sakura/core/platform.hpp"

namespace sakura::core {

Application::Application(std::shared_ptr<IWindow> window,
                         std::shared_ptr<Logger> logger,
                         UpdateFunction update)
    : window_(std::move(window)), logger_(std::move(logger)), update_(std::move(update)) {
  if (!window_) {
    throw std::invalid_argument("Application requires a window");
  }
  if (!logger_) {
    throw std::invalid_argument("Application requires a logger");
  }
  if (!update_) {
    update_ = [](float) {};
  }
}

int Application::run() {
  bool expected = false;
  if (!running_.compare_exchange_strong(expected, true)) {
    throw std::logic_error("Application::run cannot be entered recursively");
  }
  stop_requested_.store(false);

  try {
    auto previous = SteadyClock::now();
    while (!stop_requested_.load() && !window_->should_close()) {
      input_.begin_frame();
      window_->poll_events();
      if (window_->should_close() || stop_requested_.load()) {
        break;
      }

      const auto now = SteadyClock::now();
      const float delta = std::chrono::duration<float>(now - previous).count();
      previous = now;
      update_(delta);
    }
  } catch (...) {
    running_.store(false);
    throw;
  }

  running_.store(false);
  return 0;
}

void Application::request_stop() noexcept {
  stop_requested_.store(true);
}

bool Application::is_running() const noexcept {
  return running_.load();
}

EventBus& Application::events() noexcept {
  return events_;
}

Input& Application::input() noexcept {
  return input_;
}

}  // namespace sakura::core
