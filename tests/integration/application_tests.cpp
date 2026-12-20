#include "sakura/core/application.hpp"

#include <memory>
#include <stdexcept>
#include <string>

#include "test_framework.hpp"

namespace {

struct TestEvent {
  int value;
};

class TestWindow final : public sakura::core::IWindow {
 public:
  explicit TestWindow(int close_after_poll = 0) : close_after_poll_(close_after_poll) {}

  const sakura::core::WindowDescription& description() const noexcept override {
    return description_;
  }

  void* native_handle() noexcept override {
    return this;
  }

  bool should_close() const noexcept override {
    return close_requested_;
  }

  void request_close() noexcept override {
    close_requested_ = true;
  }

  void poll_events() override {
    ++poll_count_;
    if (close_after_poll_ > 0 && poll_count_ >= close_after_poll_) {
      request_close();
    }
  }

  bool is_focused() const noexcept override {
    return true;
  }

  int poll_count() const noexcept {
    return poll_count_;
  }

 private:
  sakura::core::WindowDescription description_{};
  bool close_requested_{false};
  int close_after_poll_{0};
  int poll_count_{0};
};

void application_stops_from_update() {
  auto window = std::make_shared<TestWindow>();
  auto logger = std::make_shared<sakura::core::Logger>("application-test");
  int updates = 0;
  float total_delta = 0.0F;
  sakura::core::Application* application_pointer = nullptr;

  sakura::core::Application application(window, logger, [&](float delta) {
    ++updates;
    total_delta += delta;
    if (updates == 3) {
      application_pointer->request_stop();
    }
  });
  application_pointer = &application;

  SAKURA_CHECK(application.run() == 0);
  SAKURA_CHECK(updates == 3);
  SAKURA_CHECK(window->poll_count() == 3);
  SAKURA_CHECK(total_delta >= 0.0F);
  SAKURA_CHECK(!application.is_running());
}

void application_honors_window_close() {
  auto window = std::make_shared<TestWindow>(2);
  int updates = 0;
  sakura::core::Application application(window, std::make_shared<sakura::core::Logger>(), [&](float) { ++updates; });
  SAKURA_CHECK(application.run() == 0);
  SAKURA_CHECK(updates == 1);
  SAKURA_CHECK(window->poll_count() == 2);
}

void application_exposes_core_services() {
  auto window = std::make_shared<TestWindow>(1);
  sakura::core::Application application(window);
  int event_value = 0;
  application.events().subscribe<TestEvent>([&](const TestEvent& event) { event_value = event.value; });
  application.events().publish(TestEvent{9});
  application.input().set_key_state(65, true);
  SAKURA_CHECK(event_value == 9);
  SAKURA_CHECK(application.input().is_key_down(65));
  SAKURA_CHECK(application.run() == 0);
}

void application_validates_arguments() {
  bool null_window_threw = false;
  try {
    sakura::core::Application application(nullptr);
    (void)application;
  } catch (const std::invalid_argument&) {
    null_window_threw = true;
  }
  SAKURA_CHECK(null_window_threw);

  bool null_logger_threw = false;
  try {
    sakura::core::Application application(std::make_shared<TestWindow>(), nullptr);
    (void)application;
  } catch (const std::invalid_argument&) {
    null_logger_threw = true;
  }
  SAKURA_CHECK(null_logger_threw);
}

void application_cleans_up_after_exception() {
  auto window = std::make_shared<TestWindow>();
  sakura::core::Application application(window, std::make_shared<sakura::core::Logger>(), [](float) {
    throw std::runtime_error("intentional update failure");
  });
  bool threw = false;
  try {
    (void)application.run();
  } catch (const std::runtime_error&) {
    threw = true;
  }
  SAKURA_CHECK(threw);
  SAKURA_CHECK(!application.is_running());
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("application stops from update", application_stops_from_update, failures);
  sakura::testing::run_test("application honors window close", application_honors_window_close, failures);
  sakura::testing::run_test("application exposes core services", application_exposes_core_services, failures);
  sakura::testing::run_test("application validates arguments", application_validates_arguments, failures);
  sakura::testing::run_test("application cleans up after exception", application_cleans_up_after_exception, failures);
  return failures == 0 ? 0 : 1;
}
