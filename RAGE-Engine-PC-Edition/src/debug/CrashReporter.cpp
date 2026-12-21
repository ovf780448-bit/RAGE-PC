#include "debug/CrashReporter.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>

#include <chrono>
#include <filesystem>
#include <string>

namespace rage {

CrashReporter* CrashReporter::activeReporter_ = nullptr;

bool CrashReporter::install(const std::filesystem::path& outputDirectory, std::string* error) {
  std::error_code ec;
  std::filesystem::create_directories(outputDirectory, ec);
  if (ec) {
    if (error) *error = "Could not create crash dump directory: " + ec.message();
    return false;
  }
  outputDirectory_ = outputDirectory;
  activeReporter_ = this;
  SetUnhandledExceptionFilter(reinterpret_cast<LPTOP_LEVEL_EXCEPTION_FILTER>(&CrashReporter::exceptionFilter));
  installed_ = true;
  if (error) error->clear();
  return true;
}

void CrashReporter::uninstall() {
  if (activeReporter_ == this) {
    SetUnhandledExceptionFilter(nullptr);
    activeReporter_ = nullptr;
  }
  installed_ = false;
}

long __stdcall CrashReporter::exceptionFilter(void* exceptionPointers) {
  CrashReporter* reporter = activeReporter_;
  if (!reporter || !exceptionPointers) return EXCEPTION_CONTINUE_SEARCH;

  const auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
  const auto path = reporter->outputDirectory_ /
    (L"RAGE-Crash-" + std::to_wstring(stamp) + L".dmp");
  HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return EXCEPTION_CONTINUE_SEARCH;

  MINIDUMP_EXCEPTION_INFORMATION exceptionInfo{};
  exceptionInfo.ThreadId = GetCurrentThreadId();
  exceptionInfo.ExceptionPointers = static_cast<EXCEPTION_POINTERS*>(exceptionPointers);
  exceptionInfo.ClientPointers = FALSE;
  const auto dumpType = static_cast<MINIDUMP_TYPE>(
    MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory);
  const BOOL written = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file,
    dumpType, &exceptionInfo, nullptr, nullptr);
  CloseHandle(file);
  return written ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
}

} // namespace rage
