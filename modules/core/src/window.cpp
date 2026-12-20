#include "sakura/core/window.hpp"

#ifdef SAKURA_HAS_GLFW
#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#include <GLFW/glfw3.h>

#include <cstddef>
#include <mutex>
#include <string>
#endif

namespace sakura::core {
namespace {

#ifdef SAKURA_HAS_GLFW
std::mutex glfw_mutex;
std::size_t glfw_users = 0;
bool glfw_initialized = false;

std::string glfw_error_message(const char* fallback) {
  const char* description = nullptr;
  const auto code = glfwGetError(&description);
  if (description != nullptr) {
    return "GLFW error " + std::to_string(code) + ": " + description;
  }
  return fallback;
}
#endif

}  // namespace

bool WindowSystem::initialize(std::string& error_message) {
#ifndef SAKURA_HAS_GLFW
  error_message = "SakuraCore was built without windowing (SAKURA_ENABLE_WINDOWING=OFF)";
  return false;
#else
  std::lock_guard lock(glfw_mutex);
  if (glfw_users != 0U) {
    error_message.clear();
    return true;
  }

  glfwSetErrorCallback([](int, const char*) {});
  if (glfwInit() != GLFW_TRUE) {
    error_message = glfw_error_message("GLFW initialization failed");
    return false;
  }
  glfw_initialized = true;
  glfw_users = 1;
  error_message.clear();
  return true;
#endif
}

void WindowSystem::shutdown() noexcept {
#ifdef SAKURA_HAS_GLFW
  std::lock_guard lock(glfw_mutex);
  if (glfw_users == 0U) {
    return;
  }
  --glfw_users;
  if (glfw_users == 0U && glfw_initialized) {
    glfwTerminate();
    glfw_initialized = false;
  }
#endif
}

bool WindowSystem::is_initialized() noexcept {
#ifdef SAKURA_HAS_GLFW
  std::lock_guard lock(glfw_mutex);
  return glfw_initialized;
#else
  return false;
#endif
}

}  // namespace sakura::core
