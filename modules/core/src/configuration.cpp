#include "sakura/core/configuration.hpp"

#include <fstream>
#include <system_error>

namespace sakura::core {
namespace {

class TemporaryFile {
 public:
  explicit TemporaryFile(std::filesystem::path path) : path_(std::move(path)) {}
  ~TemporaryFile() {
    if (!path_.empty()) {
      std::error_code error;
      std::filesystem::remove(path_, error);
    }
  }

  TemporaryFile(const TemporaryFile&) = delete;
  TemporaryFile& operator=(const TemporaryFile&) = delete;

  const std::filesystem::path& path() const noexcept {
    return path_;
  }

  void release() noexcept {
    path_.clear();
  }

 private:
  std::filesystem::path path_;
};

std::string path_string(const std::filesystem::path& path) {
  return path.string();
}

}  // namespace

Configuration::Configuration() : root_(Json::object()) {}

Configuration::Configuration(Json root) : root_(std::move(root)) {
  if (!root_.is_object()) {
    throw ConfigurationError("configuration root must be a JSON object");
  }
}

Configuration Configuration::load(const std::filesystem::path& path) {
  std::ifstream input(path);
  if (!input) {
    throw ConfigurationError("cannot open configuration for reading: " + path_string(path));
  }

  try {
    Json root = Json::parse(input);
    return Configuration(std::move(root));
  } catch (const ConfigurationError&) {
    throw;
  } catch (const std::exception& error) {
    throw ConfigurationError("cannot parse configuration '" + path_string(path) + "': " + error.what());
  }
}

void Configuration::save(const std::filesystem::path& path) const {
  if (!root_.is_object()) {
    throw ConfigurationError("cannot save a non-object configuration root");
  }

  const auto parent = path.parent_path();
  if (!parent.empty()) {
    std::error_code error;
    std::filesystem::create_directories(parent, error);
    if (error) {
      throw ConfigurationError("cannot create configuration directory '" + path_string(parent) + "': " + error.message());
    }
  }

  auto temporary_path = path;
  temporary_path += ".tmp";
  TemporaryFile temporary(temporary_path);

  {
    std::ofstream output(temporary.path(), std::ios::trunc);
    if (!output) {
      throw ConfigurationError("cannot open temporary configuration for writing: " + path_string(temporary.path()));
    }
    output << root_.dump(2) << '\n';
    output.flush();
    if (!output) {
      throw ConfigurationError("cannot write temporary configuration: " + path_string(temporary.path()));
    }
  }

  std::error_code error;
  std::filesystem::rename(temporary.path(), path, error);
  if (error) {
    throw ConfigurationError("cannot replace configuration '" + path_string(path) + "': " + error.message());
  }
  temporary.release();
}

const Configuration::Json& Configuration::data() const noexcept {
  return root_;
}

Configuration::Json& Configuration::data() noexcept {
  return root_;
}

bool Configuration::contains(const std::string& pointer) const {
  try {
    if (pointer.empty()) {
      return true;
    }
    (void)root_.at(Json::json_pointer(pointer));
    return true;
  } catch (const Json::exception&) {
    return false;
  }
}

}  // namespace sakura::core
