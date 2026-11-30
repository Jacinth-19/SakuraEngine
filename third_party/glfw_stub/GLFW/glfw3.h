#pragma once
// Minimal standard GLFW 3.3 C API header stub used strictly for headless C++20 compile-time
// verification of VulkanRenderer.cpp when system libglfw3-dev is not installed.

#include <cstdint>

extern "C" {

struct GLFWwindow;
struct GLFWmonitor;

using GLFWframebuffersizefun = void (*)(GLFWwindow*, int, int);

#define GLFW_TRUE       1
#define GLFW_FALSE      0
#define GLFW_PRESS      1
#define GLFW_RELEASE    0
#define GLFW_CLIENT_API 0x00022001
#define GLFW_NO_API     0
#define GLFW_RESIZABLE  0x00020003

#define GLFW_KEY_0      48
#define GLFW_KEY_1      49
#define GLFW_KEY_6      54
#define GLFW_KEY_A      65
#define GLFW_KEY_B      66
#define GLFW_KEY_C      67
#define GLFW_KEY_D      68
#define GLFW_KEY_E      69
#define GLFW_KEY_F      70
#define GLFW_KEY_G      71
#define GLFW_KEY_H      72
#define GLFW_KEY_J      74
#define GLFW_KEY_K      75
#define GLFW_KEY_L      76
#define GLFW_KEY_M      77
#define GLFW_KEY_O      79
#define GLFW_KEY_P      80
#define GLFW_KEY_R      82
#define GLFW_KEY_S      83
#define GLFW_KEY_T      84
#define GLFW_KEY_V      86
#define GLFW_KEY_W      87
#define GLFW_KEY_ESCAPE 256
#define GLFW_KEY_RIGHT  262
#define GLFW_KEY_LEFT   263
#define GLFW_KEY_DOWN   264
#define GLFW_KEY_UP     265
#define GLFW_KEY_F1     290
#define GLFW_KEY_F2     291
#define GLFW_KEY_LAST   348

int glfwInit(void);
void glfwTerminate(void);
void glfwWindowHint(int hint, int value);
GLFWwindow* glfwCreateWindow(int width, int height, const char* title, GLFWmonitor* monitor, GLFWwindow* share);
void glfwDestroyWindow(GLFWwindow* window);
int glfwWindowShouldClose(GLFWwindow* window);
void glfwSetWindowShouldClose(GLFWwindow* window, int value);
void glfwSetWindowTitle(GLFWwindow* window, const char* title);
void glfwSetWindowUserPointer(GLFWwindow* window, void* pointer);
void* glfwGetWindowUserPointer(GLFWwindow* window);
GLFWframebuffersizefun glfwSetFramebufferSizeCallback(GLFWwindow* window, GLFWframebuffersizefun callback);
void glfwGetFramebufferSize(GLFWwindow* window, int* width, int* height);
void glfwPollEvents(void);
void glfwWaitEvents(void);
int glfwGetKey(GLFWwindow* window, int key);
const char** glfwGetRequiredInstanceExtensions(std::uint32_t* count);

#ifdef VK_VERSION_1_0
VkResult glfwCreateWindowSurface(VkInstance instance, GLFWwindow* window, const VkAllocationCallbacks* allocator, VkSurfaceKHR* surface);
#endif

} // extern "C"
