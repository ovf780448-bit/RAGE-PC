#include "debug/Logger.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}
}

int main() {
  using rage::debug::LogLevel;
  using rage::debug::Logger;

  const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto root = std::filesystem::temp_directory_path() /
                    ("rage_logger_tests_" + std::to_string(suffix));
  const auto file = root / "nested" / "startup.log";

  try {
    Logger logger;
    std::string error;
    require(logger.open(file, LogLevel::Info, &error), "Logger must create its parent directory and open the file.");
    require(error.empty(), "Successful logger open must clear the error string.");
    require(logger.isOpen(), "Logger must report an open stream.");
    logger.write(LogLevel::Trace, "filtered trace");
    logger.write(LogLevel::Info, "engine boot");
    logger.write(LogLevel::Warning, "missing optional asset");

    std::vector<std::thread> writers;
    for (int thread = 0; thread < 4; ++thread) {
      writers.emplace_back([&logger, thread] {
        for (int index = 0; index < 25; ++index) {
          logger.write(LogLevel::Info, "worker " + std::to_string(thread) +
                                       " message " + std::to_string(index));
        }
      });
    }
    for (auto& writer : writers) writer.join();

    logger.close();
    require(!logger.isOpen(), "Logger must report closed after close().");

    std::ifstream input(file);
    require(input.good(), "Logger output file must exist and be readable.");
    const std::string contents((std::istreambuf_iterator<char>(input)),
                               std::istreambuf_iterator<char>());
    require(contents.find("engine boot") != std::string::npos, "Info messages must be written.");
    require(contents.find("missing optional asset") != std::string::npos,
            "Warning messages must be written.");
    require(contents.find("filtered trace") == std::string::npos,
            "Messages below the configured threshold must be filtered.");
    require(contents.find("[INFO]") != std::string::npos &&
            contents.find("[WARNING]") != std::string::npos,
            "Log records must include their level.");
    std::size_t workerMessages = 0;
    std::size_t offset = 0;
    while ((offset = contents.find("worker ", offset)) != std::string::npos) {
      ++workerMessages;
      offset += 7;
    }
    require(workerMessages == 100, "Concurrent log writers must preserve every message.");

    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    std::cout << "RAGE logger tests passed.\n";
    return 0;
  } catch (const std::exception& exception) {
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    std::cerr << "RAGE logger test failed: " << exception.what() << '\n';
    return 1;
  }
}
