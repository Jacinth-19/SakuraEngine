#include "Input.h"
#include <unordered_map>

namespace Walnut {

namespace {
std::unordered_map<int, bool> s_KeyState;
std::unordered_map<int, bool> s_MouseState;
float s_MouseX = 0.0f;
float s_MouseY = 0.0f;
CursorMode s_CursorMode = CursorMode::Normal;
} // namespace

bool Input::IsKeyDown(KeyCode keycode) {
    const auto it = s_KeyState.find(static_cast<int>(keycode));
    return it != s_KeyState.end() ? it->second : false;
}

bool Input::IsMouseButtonDown(MouseButton button) {
    const auto it = s_MouseState.find(static_cast<int>(button));
    return it != s_MouseState.end() ? it->second : false;
}

std::pair<float, float> Input::GetMousePosition() {
    return {s_MouseX, s_MouseY};
}

void Input::SetCursorMode(CursorMode mode) {
    s_CursorMode = mode;
}

void Input::InjectMousePosition(float x, float y) {
    s_MouseX = x;
    s_MouseY = y;
}

void Input::InjectMouseButton(MouseButton button, bool down) {
    s_MouseState[static_cast<int>(button)] = down;
}

void Input::InjectKey(KeyCode keycode, bool down) {
    s_KeyState[static_cast<int>(keycode)] = down;
}

} // namespace Walnut
