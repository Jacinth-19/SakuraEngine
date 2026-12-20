#pragma once

#include <stdexcept>
#include <string>

namespace sakura::core {

struct WindowDescription {
  std::string title{"Sakura Engine"};
  int width{1280};
  int height{720};
  bool resizable{true};
  bool visible{true};
};

class WindowError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

class IWindow {
 public:
  virtual ~IWindow() = default;

  virtual const WindowDescription& description() const noexcept = 0;
  virtual void* native_handle() noexcept = 0;
  virtual bool should_close() const noexcept = 0;
  virtual void request_close() noexcept = 0;
  virtual void poll_events() = 0;
  virtual bool is_focused() const noexcept = 0;
};

class WindowSystem {
 public:
  // Initializes GLFW when available and reference counts multiple users.
  // Returns false with a diagnostic instead of throwing on initialization failure.
  static bool initialize(std::string& error_message);
  static void shutdown() noexcept;
  static bool is_initialized() noexcept;
};

#ifdef SAKURA_HAS_GLFW
class GlfwWindow final : public IWindow {
 public:
  explicit GlfwWindow(WindowDescription description = {});
  ~GlfwWindow() override;

  GlfwWindow(const GlfwWindow&) = delete;
  GlfwWindow& operator=(const GlfwWindow&) = delete;
  GlfwWindow(GlfwWindow&&) = delete;
  GlfwWindow& operator=(GlfwWindow&&) = delete;

  const WindowDescription& description() const noexcept override;
  void* native_handle() noexcept override;
  bool should_close() const noexcept override;
  void request_close() noexcept override;
  void poll_events() override;
  bool is_focused() const noexcept override;

 private:
  WindowDescription description_;
  void* handle_{nullptr};
};
#endif

}  // namespace sakura::core
