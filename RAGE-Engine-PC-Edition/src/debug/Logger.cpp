#include "debug/Logger.hpp"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <system_error>

namespace rage::debug {

Logger::~Logger() { close(); }

bool Logger::open(const std::filesystem::path& filePath,
                  LogLevel minimumLevel, std::string* error) {
  std::lock_guard lock(mutex_);
  if (stream_.is_open()) stream_.close();

  std::error_code ec;
  const auto parent = filePath.parent_path();
  if (!parent.empty()) {
    std::filesystem::create_directories(parent, ec);
    if (ec) {
      if (error) *error = "Could not create log directory: " + ec.message();
      return false;
    }
  }

  stream_.open(filePath, std::ios::out | std::ios::app);
  if (!stream_.is_open()) {
    if (error) *error = "Could not open log file: " + filePath.string();
    return false;
  }

  minimumLevel_ = minimumLevel;
  if (error) error->clear();
  return true;
}

void Logger::write(LogLevel level, std::string_view message) noexcept {
  try {
    std::lock_guard lock(mutex_);
    if (!stream_.is_open() || static_cast<int>(level) < static_cast<int>(minimumLevel_))
      return;

    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
      now.time_since_epoch()).count() % 1000;
    std::tm localTime{};
#if defined(_WIN32)
    localtime_s(&localTime, &time);
#else
    localtime_r(&time, &localTime);
#endif
    stream_ << '[' << std::put_time(&localTime, "%Y-%m-%d %H:%M:%S")
            << '.' << std::setw(3) << std::setfill('0') << milliseconds
            << "] [" << levelName(level) << "] " << message << '\n';
    if (level == LogLevel::Warning || level == LogLevel::Error ||
        level == LogLevel::Critical) stream_.flush();
  } catch (...) {
    // Logging must never turn an engine error into a second exception.
  }
}

void Logger::flush() noexcept {
  try {
    std::lock_guard lock(mutex_);
    if (stream_.is_open()) stream_.flush();
  } catch (...) {}
}

void Logger::close() noexcept {
  try {
    std::lock_guard lock(mutex_);
    if (stream_.is_open()) {
      stream_.flush();
      stream_.close();
    }
  } catch (...) {}
}

bool Logger::isOpen() const noexcept {
  std::lock_guard lock(mutex_);
  return stream_.is_open();
}

const char* Logger::levelName(LogLevel level) noexcept {
  switch (level) {
    case LogLevel::Trace: return "TRACE";
    case LogLevel::Info: return "INFO";
    case LogLevel::Warning: return "WARNING";
    case LogLevel::Error: return "ERROR";
    case LogLevel::Critical: return "CRITICAL";
  }
  return "UNKNOWN";
}

} // namespace rage::debug
