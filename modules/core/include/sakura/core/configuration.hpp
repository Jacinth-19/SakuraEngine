#pragma once

#include <filesystem>
#include <stdexcept>
#include <string>
#include <utility>

#include <nlohmann/json.hpp>

namespace sakura::core {

class ConfigurationError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

class Configuration {
 public:
  using Json = nlohmann::json;

  Configuration();
  explicit Configuration(Json root);

  static Configuration load(const std::filesystem::path& path);
  void save(const std::filesystem::path& path) const;

  const Json& data() const noexcept;
  Json& data() noexcept;

  // JSON-pointer syntax is used, for example "/renderer/quality".
  // Missing or incompatible values return default_value.
  template <typename T>
  T get(const std::string& pointer, T default_value) const {
    try {
      if (pointer.empty()) {
        return root_.get<T>();
      }
      return root_.at(Json::json_pointer(pointer)).get<T>();
    } catch (const Json::exception&) {
      return default_value;
    }
  }

  template <typename T>
  void set(const std::string& pointer, T&& value) {
    if (pointer.empty()) {
      Json replacement(std::forward<T>(value));
      if (!replacement.is_object()) {
        throw ConfigurationError("configuration root must be a JSON object");
      }
      root_ = std::move(replacement);
      return;
    }
    root_[Json::json_pointer(pointer)] = Json(std::forward<T>(value));
  }

  bool contains(const std::string& pointer) const;

 private:
  Json root_;
};

}  // namespace sakura::core
