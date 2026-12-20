#include "sakura/core/glfw_input.hpp"

#ifdef SAKURA_HAS_GLFW

#include <stdexcept>

namespace sakura::core {
namespace {

GlfwInput* binding_from(GLFWwindow* window) {
  return static_cast<GlfwInput*>(glfwGetWindowUserPointer(window));
}

}  // namespace

GlfwInput::GlfwInput(Input& input, GLFWwindow* window) : input_(&input), window_(window) {
  if (window_ == nullptr) {
    throw std::invalid_argument("GlfwInput requires a GLFW window");
  }
  if (glfwGetWindowUserPointer(window_) != nullptr) {
    throw std::runtime_error("GlfwInput cannot replace an existing GLFW window user pointer");
  }

  glfwSetWindowUserPointer(window_, this);
  glfwSetKeyCallback(window_, &GlfwInput::key_callback);
  glfwSetMouseButtonCallback(window_, &GlfwInput::mouse_button_callback);
  glfwSetCursorPosCallback(window_, &GlfwInput::cursor_position_callback);
}

GlfwInput::~GlfwInput() {
  if (window_ != nullptr && glfwGetWindowUserPointer(window_) == this) {
    glfwSetKeyCallback(window_, nullptr);
    glfwSetMouseButtonCallback(window_, nullptr);
    glfwSetCursorPosCallback(window_, nullptr);
    glfwSetWindowUserPointer(window_, nullptr);
  }
}

void GlfwInput::key_callback(GLFWwindow* window, int key, int scancode, int action, int mods) {
  (void)scancode;
  (void)mods;
  auto* self = binding_from(window);
  if (self == nullptr || key < 0) {
    return;
  }
  const auto native_key = static_cast<Key>(key);
  if (action == GLFW_PRESS || action == GLFW_REPEAT) {
    self->input_->set_key_state(native_key, true);
  } else if (action == GLFW_RELEASE) {
    self->input_->set_key_state(native_key, false);
  }
}

void GlfwInput::mouse_button_callback(GLFWwindow* window, int button, int action, int mods) {
  (void)mods;
  auto* self = binding_from(window);
  if (self == nullptr || button < 0) {
    return;
  }
  const auto native_button = static_cast<MouseButton>(button);
  if (action == GLFW_PRESS) {
    self->input_->set_mouse_button_state(native_button, true);
  } else if (action == GLFW_RELEASE) {
    self->input_->set_mouse_button_state(native_button, false);
  }
}

void GlfwInput::cursor_position_callback(GLFWwindow* window, double x, double y) {
  auto* self = binding_from(window);
  if (self != nullptr) {
    self->input_->set_mouse_position(static_cast<float>(x), static_cast<float>(y));
  }
}

}  // namespace sakura::core

#endif
