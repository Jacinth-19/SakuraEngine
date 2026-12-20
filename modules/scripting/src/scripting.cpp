#include "sakura/scripting/scripting.hpp"

#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <utility>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

namespace sakura::scripting {
namespace {

struct BindingContext {
  scene::Scene* scene{nullptr};
};

BindingContext* binding_context(lua_State* state) {
  return static_cast<BindingContext*>(lua_touserdata(state, lua_upvalueindex(1)));
}

bool read_entity(lua_State* state, int index, scene::Entity& entity) {
  const lua_Integer raw = luaL_checkinteger(state, index);
  if (raw < 0 || static_cast<lua_Unsigned>(raw) >
                     static_cast<lua_Unsigned>(std::numeric_limits<scene::EntityId>::max())) {
    return false;
  }
  entity = static_cast<scene::Entity>(static_cast<scene::EntityId>(raw));
  return true;
}

int binding_entity_exists(lua_State* state) {
  BindingContext* context = binding_context(state);
  if (context == nullptr || context->scene == nullptr) {
    return luaL_error(state, "sakura Scene is not bound");
  }
  scene::Entity entity = scene::null_entity;
  if (!read_entity(state, 1, entity)) {
    return luaL_error(state, "entity ID is outside the EnTT identifier range");
  }
  lua_pushboolean(state, context->scene->valid(entity) ? 1 : 0);
  return 1;
}

int binding_entity_count(lua_State* state) {
  BindingContext* context = binding_context(state);
  if (context == nullptr || context->scene == nullptr) {
    return luaL_error(state, "sakura Scene is not bound");
  }
  lua_pushinteger(state, static_cast<lua_Integer>(context->scene->entity_count()));
  return 1;
}

int binding_get_position(lua_State* state) {
  BindingContext* context = binding_context(state);
  if (context == nullptr || context->scene == nullptr) {
    return luaL_error(state, "sakura Scene is not bound");
  }
  scene::Entity entity = scene::null_entity;
  if (!read_entity(state, 1, entity)) {
    return luaL_error(state, "entity ID is outside the EnTT identifier range");
  }
  const char* error = nullptr;
  glm::vec3 position(0.0F);
  try {
    if (!context->scene->valid(entity)) {
      error = "entity is not valid in the bound Scene";
    } else if (!context->scene->has_component<scene::Transform>(entity)) {
      error = "entity does not have a Transform";
    } else {
      position = context->scene->get_component<scene::Transform>(entity).position;
    }
  } catch (const std::exception&) {
    error = "could not read the Scene Transform";
  } catch (...) {
    error = "could not read the Scene Transform";
  }
  if (error != nullptr) {
    return luaL_error(state, "%s", error);
  }
  lua_pushnumber(state, position.x);
  lua_pushnumber(state, position.y);
  lua_pushnumber(state, position.z);
  return 3;
}

int binding_set_position(lua_State* state) {
  BindingContext* context = binding_context(state);
  if (context == nullptr || context->scene == nullptr) {
    return luaL_error(state, "sakura Scene is not bound");
  }
  scene::Entity entity = scene::null_entity;
  if (!read_entity(state, 1, entity)) {
    return luaL_error(state, "entity ID is outside the EnTT identifier range");
  }
  const float x = static_cast<float>(luaL_checknumber(state, 2));
  const float y = static_cast<float>(luaL_checknumber(state, 3));
  const float z = static_cast<float>(luaL_checknumber(state, 4));
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
    return luaL_error(state, "position values must be finite");
  }

  const char* error = nullptr;
  try {
    if (!context->scene->valid(entity)) {
      error = "entity is not valid in the bound Scene";
    } else if (!context->scene->has_component<scene::Transform>(entity)) {
      error = "entity does not have a Transform";
    } else {
      context->scene->get_component<scene::Transform>(entity).position = {x, y, z};
    }
  } catch (const std::exception&) {
    error = "could not write the Scene Transform";
  } catch (...) {
    error = "could not write the Scene Transform";
  }
  if (error != nullptr) {
    return luaL_error(state, "%s", error);
  }
  return 0;
}

void open_safe_library(lua_State* state, const char* name, lua_CFunction open_function) {
  luaL_requiref(state, name, open_function, 1);
  lua_pop(state, 1);
}

void open_safe_libraries(lua_State* state) {
  // Deliberately do not open io, os, debug, or package. luaopen_base also
  // installs file-loading helpers, so remove those explicitly: merely omitting
  // io/os/package would leave host-file access through dofile/loadfile.
  open_safe_library(state, LUA_GNAME, luaopen_base);
  lua_pushnil(state);
  lua_setglobal(state, "dofile");
  lua_pushnil(state);
  lua_setglobal(state, "loadfile");
  open_safe_library(state, LUA_COLIBNAME, luaopen_coroutine);
  open_safe_library(state, LUA_TABLIBNAME, luaopen_table);
  open_safe_library(state, LUA_STRLIBNAME, luaopen_string);
  open_safe_library(state, LUA_UTF8LIBNAME, luaopen_utf8);
  open_safe_library(state, LUA_MATHLIBNAME, luaopen_math);
}

void register_bindings(lua_State* state, BindingContext* context) {
  auto bind = [state, context](const char* name, lua_CFunction function) {
    lua_pushlightuserdata(state, context);
    lua_pushcclosure(state, function, 1);
    lua_setglobal(state, name);
  };
  bind("sakura_entity_exists", binding_entity_exists);
  bind("sakura_get_entity_count", binding_entity_count);
  bind("sakura_get_position", binding_get_position);
  bind("sakura_set_position", binding_set_position);
}

}  // namespace

class ScriptRuntime::Impl {
 public:
  Impl() : state(luaL_newstate()) {
    if (state == nullptr) {
      throw ScriptingError("could not create Lua state");
    }
    try {
      open_safe_libraries(state);
      register_bindings(state, &context);
    } catch (...) {
      lua_close(state);
      state = nullptr;
      throw;
    }
  }

  ~Impl() {
    if (state != nullptr) {
      lua_close(state);
    }
  }

  [[noreturn]] void throw_lua_error(int stack_base) {
    const char* text = lua_tostring(state, -1);
    const std::string message = text != nullptr ? text : "unknown Lua error";
    lua_settop(state, stack_base);
    throw ScriptingError(message);
  }

  lua_State* state{nullptr};
  BindingContext context;
};

ScriptRuntime::ScriptRuntime() : impl_(std::make_unique<Impl>()) {}

ScriptRuntime::~ScriptRuntime() = default;

void ScriptRuntime::execute(const std::string& source, const std::string& chunk_name) {
  const int stack_base = lua_gettop(impl_->state);
  const int load_status =
      luaL_loadbuffer(impl_->state, source.data(), source.size(), chunk_name.c_str());
  if (load_status != LUA_OK) {
    impl_->throw_lua_error(stack_base);
  }
  const int run_status = lua_pcall(impl_->state, 0, LUA_MULTRET, 0);
  if (run_status != LUA_OK) {
    impl_->throw_lua_error(stack_base);
  }
  lua_settop(impl_->state, stack_base);
}

void ScriptRuntime::execute_file(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw ScriptingError("cannot open Lua script: " + path.string());
  }
  const std::string source((std::istreambuf_iterator<char>(input)),
                           std::istreambuf_iterator<char>());
  if (input.bad()) {
    throw ScriptingError("cannot read Lua script: " + path.string());
  }
  execute(source, path.string());
}

void ScriptRuntime::call_void(const std::string& function_name) {
  const int stack_base = lua_gettop(impl_->state);
  lua_getglobal(impl_->state, function_name.c_str());
  if (!lua_isfunction(impl_->state, -1)) {
    lua_settop(impl_->state, stack_base);
    throw ScriptingError("Lua function is not defined: " + function_name);
  }
  const int status = lua_pcall(impl_->state, 0, 0, 0);
  if (status != LUA_OK) {
    impl_->throw_lua_error(stack_base);
  }
  lua_settop(impl_->state, stack_base);
}

void ScriptRuntime::bind_scene(scene::Scene& scene) noexcept {
  impl_->context.scene = &scene;
}

void ScriptRuntime::unbind_scene() noexcept {
  impl_->context.scene = nullptr;
}

bool ScriptRuntime::scene_bound() const noexcept {
  return impl_->context.scene != nullptr;
}

}  // namespace sakura::scripting
