#include "platform/Window.hpp"

#include <iostream>

namespace rage {

Window::~Window() {
  destroy();
}

bool Window::create(const std::string& title, int width, int height) {
  if (handle_) return true;

  if (glfwInit() != GLFW_TRUE) {
    std::cerr << "GLFW initialization failed.\n";
    return false;
  }

  glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
  glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

  handle_ = glfwCreateWindow(width, height, title.c_str(), nullptr, nullptr);
  if (!handle_) {
    std::cerr << "Could not create RAGE desktop window.\n";
    glfwTerminate();
    return false;
  }

  glfwSetWindowUserPointer(handle_, this);
  glfwSetFramebufferSizeCallback(handle_, framebufferSizeCallback);
  framebufferResized_ = true;
  return true;
}

void Window::pollEvents() const {
  glfwPollEvents();
}

bool Window::shouldClose() const {
  return !handle_ || glfwWindowShouldClose(handle_) == GLFW_TRUE;
}

bool Window::consumeFramebufferResized() {
  const bool resized = framebufferResized_;
  framebufferResized_ = false;
  return resized;
}

void Window::framebufferSizeCallback(GLFWwindow* window, int, int) {
  auto* self = static_cast<Window*>(glfwGetWindowUserPointer(window));
  if (self) self->framebufferResized_ = true;
}

void Window::destroy() {
  if (handle_) {
    glfwSetWindowUserPointer(handle_, nullptr);
    glfwDestroyWindow(handle_);
    handle_ = nullptr;
    glfwTerminate();
  }
}

} // namespace rage
