#pragma once

#include <string>
#include <unordered_map>

namespace rage {

class Localization final {
public:
  void addTranslation(std::string locale, std::string key, std::string value);
  void setLocale(std::string locale);
  [[nodiscard]] const std::string& locale() const noexcept { return locale_; }
  [[nodiscard]] std::string translate(const std::string& key) const;
  void clear();

private:
  std::string locale_{"en"};
  std::unordered_map<std::string, std::unordered_map<std::string, std::string>> catalogs_;
};

} // namespace rage
