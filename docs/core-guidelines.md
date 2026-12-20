# SakuraCore development guidelines

These guidelines apply to the foundation module and to higher-level modules that consume it.

## Public API and ownership

- Keep platform-specific types behind interfaces. `IWindow` is the core window contract; GLFW types belong to the GLFW backend.
- Resource-owning classes use RAII and are non-copyable unless copying has explicitly defined semantics.
- Document whether an object owns, shares, or merely references another object. In particular, an input backend must not outlive the `Input` instance it updates.
- Do not add global logger or window state without a lifecycle owner. GLFW initialization is reference counted through `WindowSystem`.

## Events

`EventBus` is synchronous and thread-safe for registry operations. Handlers run on the publisher's thread. A handler that shares data with other threads must synchronize that data itself. Publishing takes a snapshot, so subscribing during a publish affects the next publish, and unsubscribing prevents later snapshot entries from running but cannot cancel an already executing handler. Exceptions propagate to the caller.

## Input frame contract

Call `Input::begin_frame()` before polling native events for a frame. It clears pressed/released transitions and pointer delta while preserving held state. Native backends call `set_key_state`, `set_mouse_button_state`, and `set_mouse_position` as events arrive. A key or button can have both pressed and released transitions in one frame if it changed twice.

Numeric key and button values are backend-defined in this foundation. `GlfwInput` performs the GLFW translation and must be destroyed before its window; it exclusively owns the window user pointer. A future strongly typed mapping can be introduced without changing the state machine, but native GLFW values must be translated deliberately.

## Configuration

Configuration roots are JSON objects. Paths use JSON Pointer syntax such as `/renderer/quality`; an empty path addresses the whole root. `get` returns the supplied default for missing or incompatible values. `load` and `save` report path-specific errors. Saves write a temporary file and rename it into place; callers must not assume cross-process locking or transactional multi-file updates.

## Window and application lifecycle

A window may be created only in a build with `SAKURA_ENABLE_WINDOWING=ON` and in an available graphical session. Headless builds return a diagnostic from `WindowSystem::initialize`; they do not emulate a window. `Application::run` polls events, calls the update callback with monotonic delta time, and exits on window close or `request_stop`. Exceptions clean up the running state before propagating.

GLFW input is attached explicitly so the application owns the `Input` instance. Construct the binding after the application and before `run`; its destruction then precedes window destruction:

```cpp
auto window = std::make_shared<sakura::core::GlfwWindow>();
sakura::core::Application application(window);
sakura::core::GlfwInput input(
    application.input(), static_cast<GLFWwindow*>(window->native_handle()));
return application.run();
```

## Testing requirements

Add focused unit tests for state transitions and error cases, plus integration tests for composed behavior. Use CTest's skip return code for unavailable platform capabilities and include the skip reason in output. Never convert a failed assertion into a skip. Run normal and sanitizer configurations where supported.
