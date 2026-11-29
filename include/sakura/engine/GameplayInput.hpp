#pragma once

#include "sakura/core/Math.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace sakura {

// ============================================================================
// Unified Gameplay Input & Action Mapping (mirrors Wicked Engine wi::input)
// ============================================================================
enum class InputButton : std::uint16_t {
    None = 0,
    // Keyboard
    KeyW, KeyA, KeyS, KeyD,
    KeySpace, KeyLeftShift, KeyLeftCtrl,
    KeyJ, KeyK, KeyL, KeyU, KeyI,
    KeyE, KeyQ, KeyR, KeyF,
    KeyEnter, KeyEscape, KeyTab,
    KeyUp, KeyDown, KeyLeft, KeyRight,
    Key1, Key2, Key3, Key4,
    // Mouse
    MouseLeft, MouseRight, MouseMiddle,
    // Gamepad (XInput / DualSense / SDL_GameController layout)
    PadSouth_A,     // Jump / Confirm
    PadEast_B,      // Dash / Cancel
    PadWest_X,      // LightAttack
    PadNorth_Y,     // HeavySlash
    PadLB, PadRB,
    PadLT, PadRT,
    PadStart, PadSelect,
    PadDPadUp, PadDPadDown, PadDPadLeft, PadDPadRight,
    PadL3, PadR3,   // LockOn
    Count
};

const char* inputButtonName(InputButton btn) noexcept;
InputButton inputButtonFromName(const std::string& name) noexcept;

struct GamepadRawState {
    bool connected{false};
    Vec2 leftStickRaw{0.0f, 0.0f};   // [-1..+1]
    Vec2 rightStickRaw{0.0f, 0.0f};  // [-1..+1]
    float leftTrigger{0.0f};         // [0..1]
    float rightTrigger{0.0f};        // [0..1]
};

struct ActionBinding {
    std::string action;
    std::vector<InputButton> buttons;
};

struct BufferedInputEntry {
    std::string action;
    std::uint64_t pressedFrame{0};
    bool consumed{false};
};

class GameplayInputSystem {
public:
    static constexpr std::size_t kButtonCount = static_cast<std::size_t>(InputButton::Count);
    static constexpr std::size_t kMaxBufferedPresses = 24u;

    GameplayInputSystem();

    void resetBindingsToDefaults();

    // Feed raw hardware / Walnut / GLFW / headless test inputs before calling beginFrameTick()
    void setButtonRaw(InputButton btn, bool isDown) noexcept;
    void addMouseDeltaRaw(float dx, float dy, float wheelDelta = 0.0f) noexcept;
    void setMousePositionRaw(float x, float y) noexcept;
    void setGamepadStateRaw(const GamepadRawState& pad) noexcept;
    void setCursorLocked(bool locked) noexcept { cursorLocked_ = locked; }
    bool isCursorLocked() const noexcept { return cursorLocked_; }

    // Advances frame counter, latches rising/falling edges, updates hold counters & 8-frame input buffer
    void beginFrameTick(float dtSeconds = 1.0f / 60.0f);

    // Wicked Engine wi::input queries (usable from C++ and Lua 5.4 input.*)
    bool down(InputButton btn) const noexcept;
    bool press(InputButton btn) const noexcept;
    bool release(InputButton btn) const noexcept;
    bool hold(InputButton btn, std::uint32_t thresholdFrames = 18u, bool continuous = false) const noexcept;

    // Virtual Action queries (checks all buttons bound to `actionName`)
    bool actionDown(const std::string& actionName) const noexcept;
    bool actionPress(const std::string& actionName) const noexcept;
    bool actionRelease(const std::string& actionName) const noexcept;
    bool actionHold(const std::string& actionName, std::uint32_t thresholdFrames = 18u, bool continuous = false) const noexcept;

    // Fighting / Action-RPG Input Buffer: consumes an unconsumed press within the last `windowFrames`!
    bool consumeBufferedAction(const std::string& actionName, std::uint32_t windowFrames = 8u) noexcept;
    bool peekBufferedAction(const std::string& actionName, std::uint32_t windowFrames = 8u) const noexcept;

    // Unified Analog Locomotion & 3rd-Person Orbit Camera Axes
    // Combines WASD/DPad digital axes + radial-deadzoned Gamepad Left/Right sticks + locked Mouse Delta!
    Vec2 moveAxis() const noexcept { return combinedMoveAxis_; }   // x=Strafe [-1..1], y=Forward [-1..1]
    Vec2 lookDelta() const noexcept { return combinedLookDelta_; } // yaw/pitch delta in radians-ready units
    Vec2 mousePosition() const noexcept { return mousePos_; }
    float mouseWheelDelta() const noexcept { return latchedWheel_; }

    static Vec2 applyRadialDeadzone(Vec2 rawStick, float innerDeadzone = 0.16f, float outerDeadzone = 0.95f) noexcept;

    // Rebinding & YAML Persistence (yaml-cpp)
    void bindAction(const std::string& actionName, std::vector<InputButton> buttons);
    const std::vector<ActionBinding>& bindings() const noexcept { return orderedBindings_; }
    const std::vector<BufferedInputEntry>& recentBuffer() const noexcept { return inputBuffer_; }
    std::uint64_t frameIndex() const noexcept { return frameCounter_; }

    float mouseSensitivity{0.0032f};
    float stickLookSensitivity{2.65f};
    float stickInnerDeadzone{0.16f};

    std::string bindingsToYaml() const;
    bool bindingsFromYaml(const std::string& yamlText);
    bool saveBindingsFile(const std::string& path = "assets/config/input_bindings.yaml") const;
    bool loadBindingsFile(const std::string& path = "assets/config/input_bindings.yaml");

private:
    std::array<bool, kButtonCount> rawButtons_{};
    std::array<bool, kButtonCount> currButtons_{};
    std::array<bool, kButtonCount> prevButtons_{};
    std::array<std::uint32_t, kButtonCount> holdFrames_{};

    GamepadRawState rawPad_{};
    Vec2 accumMouseDelta_{0.0f, 0.0f};
    float accumWheel_{0.0f};
    Vec2 mousePos_{0.0f, 0.0f};
    Vec2 smoothedMouseDelta_{0.0f, 0.0f};
    float latchedWheel_{0.0f};
    bool cursorLocked_{false};

    Vec2 combinedMoveAxis_{0.0f, 0.0f};
    Vec2 combinedLookDelta_{0.0f, 0.0f};

    std::uint64_t frameCounter_{0u};
    std::vector<ActionBinding> orderedBindings_;
    std::unordered_map<std::string, std::vector<InputButton>> actionMap_;
    std::vector<BufferedInputEntry> inputBuffer_;
};

} // namespace sakura
