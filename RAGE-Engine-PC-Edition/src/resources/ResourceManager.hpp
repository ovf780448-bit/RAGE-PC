#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace rage {

struct ResourceStatistics {
  std::size_t resourceCount{0};
  std::size_t totalBytes{0};
};

class ResourceManager final {
public:
  using BinaryResource = std::vector<std::byte>;
  using BinaryHandle = std::shared_ptr<const BinaryResource>;

  BinaryHandle loadBinary(const std::filesystem::path& path, std::string* error = nullptr);
  bool release(const std::filesystem::path& path);
  void clear();
  [[nodiscard]] ResourceStatistics statistics() const;

private:
  static std::string normalizeKey(const std::filesystem::path& path);

  mutable std::mutex mutex_;
  std::unordered_map<std::string, BinaryHandle> binaryResources_;
};

} // namespace rage
