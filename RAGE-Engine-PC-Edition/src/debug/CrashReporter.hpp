#pragma once

#include <filesystem>
#include <string>

namespace rage {

class CrashReporter final {
public:
  bool install(const std::filesystem::path& outputDirectory, std::string* error = nullptr);
  void uninstall();
  [[nodiscard]] bool installed() const noexcept { return installed_; }

private:
  static long __stdcall exceptionFilter(void* exceptionPointers);
  static CrashReporter* activeReporter_;
  std::filesystem::path outputDirectory_;
  bool installed_{false};
};

} // namespace rage
