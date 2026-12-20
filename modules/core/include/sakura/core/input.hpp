#pragma once

#include <cstdint>
#include <unordered_set>

namespace sakura::core {

// Native backends may use their own numeric key/button codes. The core input
// state is backend-independent; GLFW translation is a backend responsibility.
using Key = std::uint32_t;
using MouseButton = std::uint32_t;

struct PointerPosition {
  float x{0.0F};
  float y{0.0F};
};

class Input {
 public:
  // Clears per-frame transitions and pointer deltas, preserving held buttons.
  void begin_frame() noexcept;

  void set_key_state(Key key, bool down);
  bool is_key_down(Key key) const noexcept;
  bool was_key_pressed(Key key) const noexcept;
  bool was_key_released(Key key) const noexcept;

  void set_mouse_button_state(MouseButton button, bool down);
  bool is_mouse_button_down(MouseButton button) const noexcept;
  bool was_mouse_button_pressed(MouseButton button) const noexcept;
  bool was_mouse_button_released(MouseButton button) const noexcept;

  void set_mouse_position(float x, float y) noexcept;
  PointerPosition mouse_position() const noexcept;
  PointerPosition mouse_delta() const noexcept;

 private:
  std::unordered_set<Key> keys_down_;
  std::unordered_set<Key> keys_pressed_;
  std::unordered_set<Key> keys_released_;
  std::unordered_set<MouseButton> buttons_down_;
  std::unordered_set<MouseButton> buttons_pressed_;
  std::unordered_set<MouseButton> buttons_released_;
  PointerPosition position_{};
  PointerPosition delta_{};
};

}  // namespace sakura::core
