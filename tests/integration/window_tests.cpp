#include "sakura/core/window.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

#ifdef SAKURA_HAS_GLFW
#include "sakura/core/glfw_input.hpp"
#endif

int main() {
#ifndef SAKURA_HAS_GLFW
  std::cout << "SKIP: GLFW window backend is disabled in this headless build\n";
  return 77;
#else
  std::string error;
  if (!sakura::core::WindowSystem::initialize(error)) {
    std::cout << "SKIP: GLFW initialization is unavailable: " << error << '\n';
    return 77;
  }
  sakura::core::WindowSystem::shutdown();

  try {
    sakura::core::WindowDescription description;
    description.title = "Sakura window integration test";
    description.width = 320;
    description.height = 240;
    description.visible = false;
    sakura::core::GlfwWindow window(description);
    if (window.native_handle() == nullptr || !sakura::core::WindowSystem::is_initialized()) {
      throw std::runtime_error("GLFW window was not initialized correctly");
    }
    if (window.description().width != 320 || window.description().height != 240) {
      throw std::runtime_error("GLFW window description changed unexpectedly");
    }
    window.request_close();
    if (!window.should_close()) {
      throw std::runtime_error("GLFW close request was not retained");
    }

    auto* native_window = static_cast<GLFWwindow*>(window.native_handle());
    sakura::core::Input input;
    {
      sakura::core::GlfwInput binding(input, native_window);
      const auto require = [](bool condition, const char* message) {
        if (!condition) {
          throw std::runtime_error(message);
        }
      };

      const auto key_callback = glfwSetKeyCallback(native_window, nullptr);
      require(key_callback != nullptr, "GLFW key callback was not installed");
      key_callback(native_window, 65, 0, GLFW_PRESS, 0);
      require(input.is_key_down(65) && input.was_key_pressed(65), "GLFW key press was not translated");
      key_callback(native_window, 65, 0, GLFW_RELEASE, 0);
      require(!input.is_key_down(65) && input.was_key_released(65), "GLFW key release was not translated");
      glfwSetKeyCallback(native_window, key_callback);

      const auto button_callback = glfwSetMouseButtonCallback(native_window, nullptr);
      require(button_callback != nullptr, "GLFW mouse callback was not installed");
      button_callback(native_window, 1, GLFW_PRESS, 0);
      require(input.is_mouse_button_down(1) && input.was_mouse_button_pressed(1), "GLFW button press was not translated");
      button_callback(native_window, 1, GLFW_RELEASE, 0);
      require(!input.is_mouse_button_down(1) && input.was_mouse_button_released(1), "GLFW button release was not translated");
      glfwSetMouseButtonCallback(native_window, button_callback);

      const auto cursor_callback = glfwSetCursorPosCallback(native_window, nullptr);
      require(cursor_callback != nullptr, "GLFW cursor callback was not installed");
      cursor_callback(native_window, 12.5, -4.0);
      require(input.mouse_position().x == 12.5F && input.mouse_position().y == -4.0F,
              "GLFW cursor position was not translated");
      glfwSetCursorPosCallback(native_window, cursor_callback);
    }

    window.poll_events();
    std::cout << "PASS: GLFW window, close request, and input callbacks\n";
    return 0;
  } catch (const sakura::core::WindowError& window_error) {
    std::cout << "SKIP: GLFW window creation is unavailable: " << window_error.what() << '\n';
    return 77;
  } catch (const std::exception& test_error) {
    std::cerr << "FAIL: " << test_error.what() << '\n';
    return 1;
  }
#endif
}
