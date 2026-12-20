#pragma once

#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>

#include "sakura/scene/scene.hpp"

namespace sakura::scripting {

class ScriptingError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Owns a real Lua 5.4 VM. Lua types and headers remain private to the
// implementation. The runtime is not thread-safe and is non-copyable/non-movable.
// A bound Scene must outlive the binding; unbind before destroying that Scene.
class ScriptRuntime {
 public:
  ScriptRuntime();
  ~ScriptRuntime();

  ScriptRuntime(const ScriptRuntime&) = delete;
  ScriptRuntime& operator=(const ScriptRuntime&) = delete;
  ScriptRuntime(ScriptRuntime&&) = delete;
  ScriptRuntime& operator=(ScriptRuntime&&) = delete;

  // Compiles and executes a chunk, discarding its return values. Syntax,
  // runtime, and binding errors are reported as ScriptingError.
  void execute(const std::string& source, const std::string& chunk_name = "script");
  void execute_file(const std::filesystem::path& path);

  // Calls a global zero-argument Lua function and discards its return values.
  void call_void(const std::string& function_name);

  // Scene bindings use full versioned entity IDs represented as Lua integers:
  //   sakura_entity_exists(id) -> boolean
  //   sakura_get_entity_count() -> integer
  //   sakura_get_position(id) -> x, y, z
  //   sakura_set_position(id, x, y, z) -> no values
  // The bound Scene must contain a Transform for position access/mutation.
  void bind_scene(scene::Scene& scene) noexcept;
  void unbind_scene() noexcept;
  bool scene_bound() const noexcept;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace sakura::scripting
