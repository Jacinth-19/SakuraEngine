#pragma once

#include "sakura/core/input.hpp"

#ifdef SAKURA_HAS_GLFW

#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#include <GLFW/glfw3.h>

namespace sakura::core {

// Translates GLFW callbacks into Input state. The binding must be destroyed
// before its GLFWwindow, and only one GlfwInput may own a window's user pointer.
class GlfwInput {
 public:
  GlfwInput(Input& input, GLFWwindow* window);
  ~GlfwInput();

  GlfwInput(const GlfwInput&) = delete;
  GlfwInput& operator=(const GlfwInput&) = delete;
  GlfwInput(GlfwInput&&) = delete;
  GlfwInput& operator=(GlfwInput&&) = delete;

 private:
  static void key_callback(GLFWwindow* window, int key, int scancode, int action, int mods);
  static void mouse_button_callback(GLFWwindow* window, int button, int action, int mods);
  static void cursor_position_callback(GLFWwindow* window, double x, double y);

  Input* input_;
  GLFWwindow* window_;
};

}  // namespace sakura::core

#endif
