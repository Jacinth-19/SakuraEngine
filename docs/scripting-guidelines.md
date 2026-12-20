# Scripting guidelines

## Current scope

`SakuraScripting` owns a real Lua 5.4.7 virtual machine behind `ScriptRuntime`.
The public C++ header does not include Lua headers or expose `lua_State` types.
The runtime supports compiling/executing source strings, executing script files,
and calling global zero-argument functions. Lua syntax, runtime, file, and binding
failures are reported as `ScriptingError`; the Lua stack is restored after an
error so the same runtime can be reused.

The VM opens only base, coroutine, table, string, UTF-8, and math libraries. It
does **not** open `io`, `os`, `debug`, or `package`. The base library's
`dofile` and `loadfile` helpers are removed explicitly as well, so scripts
cannot use host file/system APIs or load arbitrary packages through this
runtime. `ScriptRuntime::execute_file` is the host-controlled file entry point.
This is a restricted embedding, not a claim of a hardened security sandbox for
untrusted scripts.

## Scene bindings

`bind_scene(scene)` enables these global functions:

- `sakura_entity_exists(id)` returns a boolean.
- `sakura_get_entity_count()` returns the current entity count.
- `sakura_get_position(id)` returns three numbers `x, y, z`.
- `sakura_set_position(id, x, y, z)` writes a real Scene Transform position.

IDs are full versioned EnTT identifiers represented as Lua integers. Invalid,
stale, or recycled IDs are rejected rather than addressing a different entity.
Position access/mutation requires a valid entity with a `Transform`; coordinates
must be finite and representable as floats. `unbind_scene()` disables all Scene
bindings. A bound Scene must outlive the binding; the runtime does not own or
reset the Scene.

Example:

```lua
sakura_set_position(1, 3, 4, 5)
local x, y, z = sakura_get_position(1)
assert(x == 3 and y == 4 and z == 5)
```

Use the actual full entity ID for a real scene; `1` above is only a format
example. Scripts do not automatically receive entity creation, physics,
rendering, audio, editor, or networking APIs. Those bindings require separate
milestones and explicit validation.

## Ownership and lifecycle

- `ScriptRuntime` is non-copyable, non-movable, and not thread-safe.
- Destroying the runtime closes the Lua state but does not destroy the Scene.
- Destroying a bound Scene before unbinding/destroying the runtime leaves a
  dangling binding; callers must enforce the documented lifetime order.
- `execute_file()` reports missing/unreadable files and uses the path as the Lua
  chunk name for diagnostics.
- No script hot reload, script component, coroutine scheduler, sandbox escape
  prevention, or persistent script asset database is implemented yet.

## Validation

Tests execute real Lua chunks and functions, verify safe-library restrictions
including failed `dofile`/`loadfile` attempts with no side effects,
read/write real Scene transforms, execute a file, recover after syntax/runtime
errors, reject invalid coordinates/entities/missing transforms, verify recycled
IDs, and check runtime/Scene lifetime behavior. Tests run headlessly with the
real VM; they do not validate a game script asset pipeline or hardware input.
See `TESTING.md` for the executed inventory.
