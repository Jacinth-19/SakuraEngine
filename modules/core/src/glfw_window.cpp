#include "sakura/core/window.hpp"

#ifdef SAKURA_HAS_GLFW

#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#include <GLFW/glfw3.h>

#include <string>
#include <utility>

namespace sakura::core {

GlfwWindow::GlfwWindow(WindowDescription description) : description_(std::move(description)) {
  std::string error;
  if (!WindowSystem::initialize(error)) {
    throw WindowError(error);
  }

  glfwWindowHint(GLFW_VISIBLE, description_.visible ? GLFW_TRUE : GLFW_FALSE);
  glfwWindowHint(GLFW_RESIZABLE, description_.resizable ? GLFW_TRUE : GLFW_FALSE);
  auto* window = glfwCreateWindow(description_.width, description_.height, description_.title.c_str(), nullptr, nullptr);
  if (window == nullptr) {
    const char* description_text = nullptr;
    const auto code = glfwGetError(&description_text);
    error = description_text != nullptr
                ? "GLFW error " + std::to_string(code) + ": " + description_text
                : "GLFW window creation failed";
    WindowSystem::shutdown();
    throw WindowError(error);
  }
  handle_ = window;
}

GlfwWindow::~GlfwWindow() {
  if (handle_ != nullptr) {
    glfwDestroyWindow(static_cast<GLFWwindow*>(handle_));
    handle_ = nullptr;
  }
  WindowSystem::shutdown();
}

const WindowDescription& GlfwWindow::description() const noexcept {
  return description_;
}

void* GlfwWindow::native_handle() noexcept {
  return handle_;
}

bool GlfwWindow::should_close() const noexcept {
  return handle_ != nullptr && glfwWindowShouldClose(static_cast<GLFWwindow*>(handle_)) == GLFW_TRUE;
}

void GlfwWindow::request_close() noexcept {
  if (handle_ != nullptr) {
    glfwSetWindowShouldClose(static_cast<GLFWwindow*>(handle_), GLFW_TRUE);
  }
}

void GlfwWindow::poll_events() {
  glfwPollEvents();
}

bool GlfwWindow::is_focused() const noexcept {
  return handle_ != nullptr && glfwGetWindowAttrib(static_cast<GLFWwindow*>(handle_), GLFW_FOCUSED) == GLFW_TRUE;
}

}  // namespace sakura::core

#endif
