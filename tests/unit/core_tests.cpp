#include "sakura/core/core.hpp"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "test_framework.hpp"

namespace {

using sakura::core::Configuration;
using sakura::core::ConfigurationError;
using sakura::core::EventBus;
using sakura::core::Input;
using sakura::core::LogLevel;
using sakura::core::Logger;

struct EventA {
  int value;
};

struct EventB {
  int value;
};

class TestDirectory {
 public:
  TestDirectory() {
    path_ = std::filesystem::current_path() / ("sakura-core-test-" + std::to_string(sakura::core::process_id()));
    std::error_code error;
    std::filesystem::remove_all(path_, error);
    std::filesystem::create_directories(path_, error);
    if (error) {
      throw std::runtime_error("cannot create test directory: " + error.message());
    }
  }

  ~TestDirectory() {
    std::error_code error;
    std::filesystem::remove_all(path_, error);
  }

  const std::filesystem::path& path() const noexcept {
    return path_;
  }

 private:
  std::filesystem::path path_;
};

void test_events() {
  EventBus bus;
  int total_a = 0;
  int total_b = 0;
  const auto first = bus.subscribe<EventA>([&](const EventA& event) { total_a += event.value; });
  bus.subscribe<EventA>([&](const EventA& event) { total_a += event.value * 2; });
  bus.subscribe<EventB>([&](const EventB& event) { total_b += event.value; });

  bus.publish(EventA{3});
  bus.publish(EventB{4});
  SAKURA_CHECK(total_a == 9);
  SAKURA_CHECK(total_b == 4);
  SAKURA_CHECK(bus.subscriber_count<EventA>() == 2U);
  SAKURA_CHECK(bus.unsubscribe<EventA>(first));
  SAKURA_CHECK(!bus.unsubscribe<EventA>(first));
  bus.publish(EventA{3});
  SAKURA_CHECK(total_a == 15);
}

void test_event_reentrancy() {
  EventBus bus;
  sakura::core::SubscriptionId self = 0;
  int calls = 0;
  self = bus.subscribe<EventA>([&](const EventA&) {
    ++calls;
    SAKURA_CHECK(bus.unsubscribe<EventA>(self));
  });
  bus.publish(EventA{1});
  bus.publish(EventA{1});
  SAKURA_CHECK(calls == 1);

  EventBus late_bus;
  int late_calls = 0;
  bool added = false;
  late_bus.subscribe<EventA>([&](const EventA&) {
    if (!added) {
      added = true;
      late_bus.subscribe<EventA>([&](const EventA&) { ++late_calls; });
    }
  });
  late_bus.publish(EventA{1});
  SAKURA_CHECK(late_calls == 0);
  late_bus.publish(EventA{1});
  SAKURA_CHECK(late_calls == 1);
}

void test_event_threads() {
  EventBus bus;
  std::atomic<int> calls{0};
  bus.subscribe<EventA>([&](const EventA&) { calls.fetch_add(1, std::memory_order_relaxed); });

  std::vector<std::thread> threads;
  for (int thread_index = 0; thread_index < 4; ++thread_index) {
    threads.emplace_back([&] {
      for (int iteration = 0; iteration < 100; ++iteration) {
        bus.publish(EventA{1});
      }
    });
  }
  for (auto& thread : threads) {
    thread.join();
  }
  SAKURA_CHECK(calls.load() == 400);
}

void test_input() {
  Input input;
  constexpr sakura::core::Key key = 65;
  constexpr sakura::core::MouseButton button = 1;

  input.set_key_state(key, true);
  SAKURA_CHECK(input.is_key_down(key));
  SAKURA_CHECK(input.was_key_pressed(key));
  SAKURA_CHECK(!input.was_key_released(key));
  input.set_key_state(key, true);
  SAKURA_CHECK(input.was_key_pressed(key));

  input.begin_frame();
  SAKURA_CHECK(input.is_key_down(key));
  SAKURA_CHECK(!input.was_key_pressed(key));
  input.set_key_state(key, false);
  SAKURA_CHECK(!input.is_key_down(key));
  SAKURA_CHECK(input.was_key_released(key));

  input.begin_frame();
  input.set_key_state(key, true);
  input.set_key_state(key, false);
  SAKURA_CHECK(input.was_key_pressed(key));
  SAKURA_CHECK(input.was_key_released(key));

  input.begin_frame();
  input.set_key_state(key, true);
  input.set_key_state(key, false);
  input.set_key_state(key, true);
  SAKURA_CHECK(input.is_key_down(key));
  SAKURA_CHECK(input.was_key_pressed(key));
  SAKURA_CHECK(input.was_key_released(key));
  input.set_key_state(key, false);

  input.set_mouse_button_state(button, true);
  SAKURA_CHECK(input.is_mouse_button_down(button));
  SAKURA_CHECK(input.was_mouse_button_pressed(button));
  input.set_mouse_position(10.0F, 20.0F);
  input.set_mouse_position(13.0F, 18.0F);
  SAKURA_CHECK(input.mouse_position().x == 13.0F);
  SAKURA_CHECK(input.mouse_position().y == 18.0F);
  SAKURA_CHECK(input.mouse_delta().x == 13.0F);
  SAKURA_CHECK(input.mouse_delta().y == 18.0F);
  input.begin_frame();
  SAKURA_CHECK(input.mouse_delta().x == 0.0F);
  SAKURA_CHECK(input.is_mouse_button_down(button));
  input.set_mouse_position(15.0F, 22.0F);
  SAKURA_CHECK(input.mouse_delta().x == 2.0F);
  SAKURA_CHECK(input.mouse_delta().y == 4.0F);
}

void test_configuration() {
  TestDirectory directory;
  Configuration configuration;
  configuration.set("/engine/name", std::string("Sakura"));
  configuration.set("/engine/number", 7);
  configuration.set("/rendering/enabled", true);

  SAKURA_CHECK(configuration.get<std::string>("/engine/name", "fallback") == "Sakura");
  SAKURA_CHECK(configuration.get<int>("/engine/number", 0) == 7);
  SAKURA_CHECK(configuration.get<bool>("/rendering/enabled", false));
  SAKURA_CHECK(configuration.get<int>("/missing", 42) == 42);
  SAKURA_CHECK(configuration.get<int>("/engine/name", 42) == 42);
  SAKURA_CHECK(configuration.contains("/engine/name"));
  SAKURA_CHECK(!configuration.contains("/missing"));

  const auto path = directory.path() / "nested" / "settings.json";
  configuration.save(path);
  auto loaded = Configuration::load(path);
  SAKURA_CHECK(loaded.get<std::string>("/engine/name", "") == "Sakura");
  SAKURA_CHECK(loaded.get<int>("/engine/number", 0) == 7);

  loaded.set("/engine/number", 8);
  loaded.save(path);
  SAKURA_CHECK(Configuration::load(path).get<int>("/engine/number", 0) == 8);
}

void test_configuration_errors() {
  TestDirectory directory;
  const auto invalid_path = directory.path() / "invalid.json";
  {
    std::ofstream output(invalid_path);
    output << "{not valid json";
  }

  bool parse_threw = false;
  try {
    (void)Configuration::load(invalid_path);
  } catch (const ConfigurationError&) {
    parse_threw = true;
  }
  SAKURA_CHECK(parse_threw);

  const auto array_path = directory.path() / "array.json";
  {
    std::ofstream output(array_path);
    output << "[]";
  }
  bool root_threw = false;
  try {
    (void)Configuration::load(array_path);
  } catch (const ConfigurationError&) {
    root_threw = true;
  }
  SAKURA_CHECK(root_threw);

  bool missing_threw = false;
  try {
    (void)Configuration::load(directory.path() / "missing.json");
  } catch (const ConfigurationError&) {
    missing_threw = true;
  }
  SAKURA_CHECK(missing_threw);

  bool invalid_root_set_threw = false;
  try {
    Configuration configuration;
    configuration.set("", nlohmann::json::array());
  } catch (const ConfigurationError&) {
    invalid_root_set_threw = true;
  }
  SAKURA_CHECK(invalid_root_set_threw);
}

void test_logging_and_platform() {
  Logger logger("core-test", LogLevel::debug);
  SAKURA_CHECK(logger.level() == LogLevel::debug);
  logger.set_level(LogLevel::warn);
  SAKURA_CHECK(logger.level() == LogLevel::warn);
  logger.debug("this message is filtered by the configured level");
  logger.warn("logger smoke test");
  logger.flush();
  SAKURA_CHECK(std::string(sakura::core::to_string(LogLevel::warn)) == "warning");

  SAKURA_CHECK(sakura::core::process_id() != 0U);
#if defined(__linux__) && !defined(__ANDROID__)
  SAKURA_CHECK(sakura::core::current_platform() == sakura::core::Platform::linux);
#endif
  SAKURA_CHECK(std::string(sakura::core::to_string(sakura::core::Platform::unknown)) == "unknown");
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("events", test_events, failures);
  sakura::testing::run_test("event reentrancy", test_event_reentrancy, failures);
  sakura::testing::run_test("event threads", test_event_threads, failures);
  sakura::testing::run_test("input", test_input, failures);
  sakura::testing::run_test("configuration", test_configuration, failures);
  sakura::testing::run_test("configuration errors", test_configuration_errors, failures);
  sakura::testing::run_test("logging and platform", test_logging_and_platform, failures);
  return failures == 0 ? 0 : 1;
}
