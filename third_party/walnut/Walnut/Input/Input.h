#pragma once

#include <utility>
#include "KeyCodes.h"

namespace Walnut {

class Input {
public:
    static bool IsKeyDown(KeyCode keycode);
    static bool IsMouseButtonDown(MouseButton button);
    static std::pair<float, float> GetMousePosition();
    static void SetCursorMode(CursorMode mode);

    // Simulated / platform input injection
    static void InjectMousePosition(float x, float y);
    static void InjectMouseButton(MouseButton button, bool down);
    static void InjectKey(KeyCode keycode, bool down);
};

} // namespace Walnut
