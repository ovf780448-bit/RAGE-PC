#include "localization/Localization.hpp"

#include <utility>

namespace rage {

void Localization::addTranslation(std::string locale, std::string key, std::string value) {
  if (locale.empty() || key.empty()) return;
  catalogs_[std::move(locale)][std::move(key)] = std::move(value);
}

void Localization::setLocale(std::string locale) {
  if (!locale.empty()) locale_ = std::move(locale);
}

std::string Localization::translate(const std::string& key) const {
  const auto active = catalogs_.find(locale_);
  if (active != catalogs_.end()) {
    const auto entry = active->second.find(key);
    if (entry != active->second.end()) return entry->second;
  }
  const auto english = catalogs_.find("en");
  if (english != catalogs_.end()) {
    const auto entry = english->second.find(key);
    if (entry != english->second.end()) return entry->second;
  }
  return key;
}

void Localization::clear() {
  catalogs_.clear();
  locale_ = "en";
}

} // namespace rage
