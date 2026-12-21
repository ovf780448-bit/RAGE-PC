#include "resources/ResourceManager.hpp"

#include <fstream>
#include <limits>

namespace rage {

std::string ResourceManager::normalizeKey(const std::filesystem::path& path) {
  return path.lexically_normal().generic_string();
}

ResourceManager::BinaryHandle ResourceManager::loadBinary(
    const std::filesystem::path& path, std::string* error) {
  const std::string key = normalizeKey(path);
  {
    std::lock_guard lock(mutex_);
    const auto found = binaryResources_.find(key);
    if (found != binaryResources_.end()) {
      if (error) error->clear();
      return found->second;
    }
  }

  std::ifstream file(path, std::ios::binary | std::ios::ate);
  if (!file) {
    if (error) *error = "Could not open resource: " + path.string();
    return {};
  }
  const auto end = file.tellg();
  if (end < 0 || static_cast<unsigned long long>(end) >
                   static_cast<unsigned long long>(std::numeric_limits<std::size_t>::max())) {
    if (error) *error = "Resource size is invalid or exceeds addressable memory.";
    return {};
  }
  const auto size = static_cast<std::size_t>(end);
  auto bytes = std::make_shared<BinaryResource>(size);
  file.seekg(0, std::ios::beg);
  if (size > 0) {
    file.read(reinterpret_cast<char*>(bytes->data()), static_cast<std::streamsize>(size));
    if (!file || static_cast<std::size_t>(file.gcount()) != size) {
      if (error) *error = "Resource read was incomplete: " + path.string();
      return {};
    }
  }

  BinaryHandle handle = bytes;
  {
    std::lock_guard lock(mutex_);
    const auto [it, inserted] = binaryResources_.emplace(key, handle);
    if (!inserted) handle = it->second;
  }
  if (error) error->clear();
  return handle;
}

bool ResourceManager::release(const std::filesystem::path& path) {
  std::lock_guard lock(mutex_);
  return binaryResources_.erase(normalizeKey(path)) > 0;
}

void ResourceManager::clear() {
  std::lock_guard lock(mutex_);
  binaryResources_.clear();
}

ResourceStatistics ResourceManager::statistics() const {
  std::lock_guard lock(mutex_);
  ResourceStatistics result;
  result.resourceCount = binaryResources_.size();
  for (const auto& [key, resource] : binaryResources_) {
    (void)key;
    if (resource) result.totalBytes += resource->size();
  }
  return result;
}

} // namespace rage
