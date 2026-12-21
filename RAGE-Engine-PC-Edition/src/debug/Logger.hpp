#pragma once

#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <string_view>

namespace rage::debug {

enum class LogLevel { Trace, Info, Warning, Error, Critical };

class Logger final {
public:
  Logger() = default;
  ~Logger();
  Logger(const Logger&) = delete;
  Logger& operator=(const Logger&) = delete;

  [[nodiscard]] bool open(const std::filesystem::path& filePath,
                          LogLevel minimumLevel = LogLevel::Trace,
                          std::string* error = nullptr);
  void write(LogLevel level, std::string_view message) noexcept;
  void flush() noexcept;
  void close() noexcept;
  [[nodiscard]] bool isOpen() const noexcept;

private:
  static const char* levelName(LogLevel level) noexcept;

  mutable std::mutex mutex_;
  std::ofstream stream_;
  LogLevel minimumLevel_{LogLevel::Trace};
};

} // namespace rage::debug
