#include "sakura/core/input.hpp"

namespace sakura::core {

void Input::begin_frame() noexcept {
  keys_pressed_.clear();
  keys_released_.clear();
  buttons_pressed_.clear();
  buttons_released_.clear();
  delta_ = {};
}

void Input::set_key_state(Key key, bool down) {
  if (down) {
    if (keys_down_.insert(key).second) {
      keys_pressed_.insert(key);
    }
  } else {
    if (keys_down_.erase(key) != 0U) {
      keys_released_.insert(key);
      // Keep a same-frame press transition as well as its release transition.
    }
  }
}

bool Input::is_key_down(Key key) const noexcept {
  return keys_down_.contains(key);
}

bool Input::was_key_pressed(Key key) const noexcept {
  return keys_pressed_.contains(key);
}

bool Input::was_key_released(Key key) const noexcept {
  return keys_released_.contains(key);
}

void Input::set_mouse_button_state(MouseButton button, bool down) {
  if (down) {
    if (buttons_down_.insert(button).second) {
      buttons_pressed_.insert(button);
    }
  } else {
    if (buttons_down_.erase(button) != 0U) {
      buttons_released_.insert(button);
    }
  }
}

bool Input::is_mouse_button_down(MouseButton button) const noexcept {
  return buttons_down_.contains(button);
}

bool Input::was_mouse_button_pressed(MouseButton button) const noexcept {
  return buttons_pressed_.contains(button);
}

bool Input::was_mouse_button_released(MouseButton button) const noexcept {
  return buttons_released_.contains(button);
}

void Input::set_mouse_position(float x, float y) noexcept {
  delta_.x += x - position_.x;
  delta_.y += y - position_.y;
  position_ = {x, y};
}

PointerPosition Input::mouse_position() const noexcept {
  return position_;
}

PointerPosition Input::mouse_delta() const noexcept {
  return delta_;
}

}  // namespace sakura::core
