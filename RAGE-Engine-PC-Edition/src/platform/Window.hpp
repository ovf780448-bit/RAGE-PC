#pragma once

#include <GLFW/glfw3.h>

#include <string>

namespace rage {

class Window final {
public:
  Window() = default;
  ~Window();

  Window(const Window&) = delete;
  Window& operator=(const Window&) = delete;

  bool create(const std::string& title, int width, int height);
  void pollEvents() const;
  [[nodiscard]] bool shouldClose() const;
  [[nodiscard]] GLFWwindow* nativeHandle() const { return handle_; }
  [[nodiscard]] bool consumeFramebufferResized();

  void destroy();

private:
  static void framebufferSizeCallback(GLFWwindow* window, int width, int height);

  GLFWwindow* handle_{nullptr};
  bool framebufferResized_{false};
};

} // namespace rage
