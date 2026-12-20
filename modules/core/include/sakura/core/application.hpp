#pragma once

#include <atomic>
#include <functional>
#include <memory>

#include "sakura/core/event_bus.hpp"
#include "sakura/core/input.hpp"
#include "sakura/core/logging.hpp"
#include "sakura/core/window.hpp"

namespace sakura::core {

class Application {
 public:
  using UpdateFunction = std::function<void(float delta_seconds)>;

  Application(std::shared_ptr<IWindow> window,
              std::shared_ptr<Logger> logger = std::make_shared<Logger>(),
              UpdateFunction update = {});
  ~Application() = default;

  Application(const Application&) = delete;
  Application& operator=(const Application&) = delete;

  // Returns zero after a normal stop. Exceptions from polling or update
  // callbacks are propagated after the running state is cleaned up.
  int run();
  void request_stop() noexcept;
  bool is_running() const noexcept;

  EventBus& events() noexcept;
  Input& input() noexcept;

 private:
  std::shared_ptr<IWindow> window_;
  std::shared_ptr<Logger> logger_;
  UpdateFunction update_;
  EventBus events_;
  Input input_;
  std::atomic<bool> stop_requested_{false};
  std::atomic<bool> running_{false};
};

}  // namespace sakura::core
