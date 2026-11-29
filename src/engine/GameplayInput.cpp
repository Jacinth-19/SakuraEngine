#include "sakura/engine/GameplayInput.hpp"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace sakura {

namespace {
struct BtnEntry {
    InputButton btn;
    const char* name;
};

constexpr BtnEntry kBtnTable[] = {
    {InputButton::None, "None"},
    {InputButton::KeyW, "KeyW"}, {InputButton::KeyA, "KeyA"},
    {InputButton::KeyS, "KeyS"}, {InputButton::KeyD, "KeyD"},
    {InputButton::KeySpace, "KeySpace"}, {InputButton::KeyLeftShift, "KeyLeftShift"},
    {InputButton::KeyLeftCtrl, "KeyLeftCtrl"},
    {InputButton::KeyJ, "KeyJ"}, {InputButton::KeyK, "KeyK"}, {InputButton::KeyL, "KeyL"},
    {InputButton::KeyU, "KeyU"}, {InputButton::KeyI, "KeyI"},
    {InputButton::KeyE, "KeyE"}, {InputButton::KeyQ, "KeyQ"},
    {InputButton::KeyR, "KeyR"}, {InputButton::KeyF, "KeyF"},
    {InputButton::KeyEnter, "KeyEnter"}, {InputButton::KeyEscape, "KeyEscape"},
    {InputButton::KeyTab, "KeyTab"},
    {InputButton::KeyUp, "KeyUp"}, {InputButton::KeyDown, "KeyDown"},
    {InputButton::KeyLeft, "KeyLeft"}, {InputButton::KeyRight, "KeyRight"},
    {InputButton::Key1, "Key1"}, {InputButton::Key2, "Key2"},
    {InputButton::Key3, "Key3"}, {InputButton::Key4, "Key4"},
    {InputButton::MouseLeft, "MouseLeft"}, {InputButton::MouseRight, "MouseRight"},
    {InputButton::MouseMiddle, "MouseMiddle"},
    {InputButton::PadSouth_A, "PadSouth_A"}, {InputButton::PadEast_B, "PadEast_B"},
    {InputButton::PadWest_X, "PadWest_X"}, {InputButton::PadNorth_Y, "PadNorth_Y"},
    {InputButton::PadLB, "PadLB"}, {InputButton::PadRB, "PadRB"},
    {InputButton::PadLT, "PadLT"}, {InputButton::PadRT, "PadRT"},
    {InputButton::PadStart, "PadStart"}, {InputButton::PadSelect, "PadSelect"},
    {InputButton::PadDPadUp, "PadDPadUp"}, {InputButton::PadDPadDown, "PadDPadDown"},
    {InputButton::PadDPadLeft, "PadDPadLeft"}, {InputButton::PadDPadRight, "PadDPadRight"},
    {InputButton::PadL3, "PadL3"}, {InputButton::PadR3, "PadR3"},
};
} // namespace

const char* inputButtonName(InputButton btn) noexcept {
    for (const auto& e : kBtnTable) {
        if (e.btn == btn) return e.name;
    }
    return "None";
}

InputButton inputButtonFromName(const std::string& name) noexcept {
    for (const auto& e : kBtnTable) {
        if (name == e.name) return e.btn;
    }
    return InputButton::None;
}

GameplayInputSystem::GameplayInputSystem() {
    resetBindingsToDefaults();
}

void GameplayInputSystem::resetBindingsToDefaults() {
    orderedBindings_.clear();
    actionMap_.clear();

    bindAction("MoveForward",  {InputButton::KeyW, InputButton::KeyUp, InputButton::PadDPadUp});
    bindAction("MoveBackward", {InputButton::KeyS, InputButton::KeyDown, InputButton::PadDPadDown});
    bindAction("MoveLeft",     {InputButton::KeyA, InputButton::KeyLeft, InputButton::PadDPadLeft});
    bindAction("MoveRight",    {InputButton::KeyD, InputButton::KeyRight, InputButton::PadDPadRight});
    bindAction("Jump",         {InputButton::KeySpace, InputButton::PadSouth_A});
    bindAction("LightAttack",  {InputButton::KeyJ, InputButton::MouseLeft, InputButton::PadWest_X});
    bindAction("HeavySlash",   {InputButton::KeyK, InputButton::MouseRight, InputButton::PadNorth_Y});
    bindAction("Dash",         {InputButton::KeyLeftShift, InputButton::KeyL, InputButton::PadEast_B, InputButton::PadRB});
    bindAction("LockOn",       {InputButton::KeyQ, InputButton::MouseMiddle, InputButton::PadR3});
    bindAction("Interact",     {InputButton::KeyE, InputButton::KeyF});
    bindAction("Confirm",      {InputButton::KeyEnter, InputButton::KeySpace, InputButton::PadSouth_A});
    bindAction("Cancel",       {InputButton::KeyEscape, InputButton::PadEast_B});
    bindAction("Pause",        {InputButton::KeyEscape, InputButton::KeyTab, InputButton::PadStart});
}

void GameplayInputSystem::bindAction(const std::string& actionName, std::vector<InputButton> buttons) {
    actionMap_[actionName] = buttons;
    for (auto& b : orderedBindings_) {
        if (b.action == actionName) {
            b.buttons = std::move(buttons);
            return;
        }
    }
    orderedBindings_.push_back(ActionBinding{actionName, std::move(buttons)});
}

void GameplayInputSystem::setButtonRaw(InputButton btn, bool isDown) noexcept {
    const auto idx = static_cast<std::size_t>(btn);
    if (idx < kButtonCount) rawButtons_[idx] = isDown;
}

void GameplayInputSystem::addMouseDeltaRaw(float dx, float dy, float wheelDelta) noexcept {
    accumMouseDelta_.x += dx;
    accumMouseDelta_.y += dy;
    accumWheel_ += wheelDelta;
}

void GameplayInputSystem::setMousePositionRaw(float x, float y) noexcept {
    mousePos_ = {x, y};
}

void GameplayInputSystem::setGamepadStateRaw(const GamepadRawState& pad) noexcept {
    rawPad_ = pad;
    if (pad.connected) {
        rawButtons_[static_cast<std::size_t>(InputButton::PadLT)] = (pad.leftTrigger > 0.45f);
        rawButtons_[static_cast<std::size_t>(InputButton::PadRT)] = (pad.rightTrigger > 0.45f);
    }
}

Vec2 GameplayInputSystem::applyRadialDeadzone(Vec2 rawStick, float innerDeadzone, float outerDeadzone) noexcept {
    const float mag = std::sqrt(rawStick.x * rawStick.x + rawStick.y * rawStick.y);
    if (mag <= innerDeadzone || mag < 1.0e-6f) {
        return {0.0f, 0.0f};
    }
    const float span = std::max(1.0e-4f, outerDeadzone - innerDeadzone);
    const float remapped = std::clamp((mag - innerDeadzone) / span, 0.0f, 1.0f);
    const float invMag = 1.0f / mag;
    return {rawStick.x * invMag * remapped, rawStick.y * invMag * remapped};
}

void GameplayInputSystem::beginFrameTick(float dtSeconds) {
    ++frameCounter_;
    prevButtons_ = currButtons_;
    currButtons_ = rawButtons_;

    for (std::size_t i = 0u; i < kButtonCount; ++i) {
        if (currButtons_[i]) {
            ++holdFrames_[i];
        } else {
            holdFrames_[i] = 0u;
        }
    }

    // Record newly pressed virtual actions into the 8-frame fighting/action combo buffer!
    for (const auto& ab : orderedBindings_) {
        if (actionPress(ab.action)) {
            if (inputBuffer_.size() >= kMaxBufferedPresses) {
                inputBuffer_.erase(inputBuffer_.begin());
            }
            inputBuffer_.push_back(BufferedInputEntry{ab.action, frameCounter_, false});
        }
    }
    // Prune stale entries older than 30 frames
    inputBuffer_.erase(
        std::remove_if(inputBuffer_.begin(), inputBuffer_.end(),
                       [this](const BufferedInputEntry& e) {
                           return (frameCounter_ > e.pressedFrame + 30u);
                       }),
        inputBuffer_.end());

    // Combine digital WASD/DPad + radial-deadzoned Gamepad Left Stick into unified [-1..1] moveAxis
    float dx = 0.0f, dy = 0.0f;
    if (actionDown("MoveRight"))    dx += 1.0f;
    if (actionDown("MoveLeft"))     dx -= 1.0f;
    if (actionDown("MoveForward"))  dy += 1.0f;
    if (actionDown("MoveBackward")) dy -= 1.0f;
    Vec2 digitalMove{dx, dy};
    const float dLen = std::sqrt(dx * dx + dy * dy);
    if (dLen > 1.0f) {
        digitalMove.x /= dLen;
        digitalMove.y /= dLen;
    }

    Vec2 stickMove{0.0f, 0.0f};
    Vec2 stickLook{0.0f, 0.0f};
    if (rawPad_.connected) {
        stickMove = applyRadialDeadzone(rawPad_.leftStickRaw, stickInnerDeadzone, 0.95f);
        stickLook = applyRadialDeadzone(rawPad_.rightStickRaw, stickInnerDeadzone, 0.95f);
    }

    combinedMoveAxis_ = (length(stickMove) > length(digitalMove)) ? stickMove : digitalMove;

    // Smooth mouse delta slightly (exponential low-pass) + add gamepad right stick orbit rate
    smoothedMouseDelta_.x = mix(smoothedMouseDelta_.x, accumMouseDelta_.x, 0.75f);
    smoothedMouseDelta_.y = mix(smoothedMouseDelta_.y, accumMouseDelta_.y, 0.75f);
    const Vec2 mouseRad = cursorLocked_
                              ? Vec2{smoothedMouseDelta_.x * mouseSensitivity, smoothedMouseDelta_.y * mouseSensitivity}
                              : Vec2{0.0f, 0.0f};
    combinedLookDelta_ = {
        mouseRad.x + stickLook.x * stickLookSensitivity * dtSeconds,
        mouseRad.y + stickLook.y * stickLookSensitivity * dtSeconds,
    };

    latchedWheel_ = accumWheel_;
    accumMouseDelta_ = {0.0f, 0.0f};
    accumWheel_ = 0.0f;
}

bool GameplayInputSystem::down(InputButton btn) const noexcept {
    const auto idx = static_cast<std::size_t>(btn);
    return idx < kButtonCount && currButtons_[idx];
}

bool GameplayInputSystem::press(InputButton btn) const noexcept {
    const auto idx = static_cast<std::size_t>(btn);
    return idx < kButtonCount && currButtons_[idx] && !prevButtons_[idx];
}

bool GameplayInputSystem::release(InputButton btn) const noexcept {
    const auto idx = static_cast<std::size_t>(btn);
    return idx < kButtonCount && !currButtons_[idx] && prevButtons_[idx];
}

bool GameplayInputSystem::hold(InputButton btn, std::uint32_t thresholdFrames, bool continuous) const noexcept {
    const auto idx = static_cast<std::size_t>(btn);
    if (idx >= kButtonCount || !currButtons_[idx]) return false;
    const std::uint32_t target = std::max(1u, thresholdFrames);
    return continuous ? (holdFrames_[idx] >= target) : (holdFrames_[idx] == target);
}

bool GameplayInputSystem::actionDown(const std::string& actionName) const noexcept {
    const auto it = actionMap_.find(actionName);
    if (it == actionMap_.end()) return false;
    for (InputButton b : it->second) {
        if (down(b)) return true;
    }
    return false;
}

bool GameplayInputSystem::actionPress(const std::string& actionName) const noexcept {
    const auto it = actionMap_.find(actionName);
    if (it == actionMap_.end()) return false;
    for (InputButton b : it->second) {
        if (press(b)) return true;
    }
    return false;
}

bool GameplayInputSystem::actionRelease(const std::string& actionName) const noexcept {
    const auto it = actionMap_.find(actionName);
    if (it == actionMap_.end()) return false;
    for (InputButton b : it->second) {
        if (release(b)) return true;
    }
    return false;
}

bool GameplayInputSystem::actionHold(const std::string& actionName, std::uint32_t thresholdFrames, bool continuous) const noexcept {
    const auto it = actionMap_.find(actionName);
    if (it == actionMap_.end()) return false;
    for (InputButton b : it->second) {
        if (hold(b, thresholdFrames, continuous)) return true;
    }
    return false;
}

bool GameplayInputSystem::peekBufferedAction(const std::string& actionName, std::uint32_t windowFrames) const noexcept {
    for (auto it = inputBuffer_.rbegin(); it != inputBuffer_.rend(); ++it) {
        if (!it->consumed && it->action == actionName &&
            (frameCounter_ <= it->pressedFrame + windowFrames)) {
            return true;
        }
    }
    return false;
}

bool GameplayInputSystem::consumeBufferedAction(const std::string& actionName, std::uint32_t windowFrames) noexcept {
    for (auto it = inputBuffer_.rbegin(); it != inputBuffer_.rend(); ++it) {
        if (!it->consumed && it->action == actionName &&
            (frameCounter_ <= it->pressedFrame + windowFrames)) {
            it->consumed = true;
            return true;
        }
    }
    return false;
}

std::string GameplayInputSystem::bindingsToYaml() const {
    YAML::Emitter out;
    out << YAML::BeginMap;
    out << YAML::Key << "sakura_input_bindings" << YAML::Value << "0.7.0";
    out << YAML::Key << "mouse_sensitivity" << YAML::Value << mouseSensitivity;
    out << YAML::Key << "stick_deadzone" << YAML::Value << stickInnerDeadzone;
    out << YAML::Key << "actions" << YAML::Value << YAML::BeginSeq;
    for (const auto& ab : orderedBindings_) {
        out << YAML::BeginMap;
        out << YAML::Key << "action" << YAML::Value << ab.action;
        out << YAML::Key << "buttons" << YAML::Value << YAML::Flow << YAML::BeginSeq;
        for (InputButton b : ab.buttons) {
            out << inputButtonName(b);
        }
        out << YAML::EndSeq;
        out << YAML::EndMap;
    }
    out << YAML::EndSeq;
    out << YAML::EndMap;
    return std::string(out.c_str());
}

bool GameplayInputSystem::bindingsFromYaml(const std::string& yamlText) {
    try {
        const YAML::Node root = YAML::Load(yamlText);
        if (!root || !root["actions"]) return false;
        mouseSensitivity = root["mouse_sensitivity"].as<float>(mouseSensitivity);
        stickInnerDeadzone = root["stick_deadzone"].as<float>(stickInnerDeadzone);
        orderedBindings_.clear();
        actionMap_.clear();
        for (const auto& item : root["actions"]) {
            const std::string act = item["action"].as<std::string>("");
            if (act.empty()) continue;
            std::vector<InputButton> btns;
            for (const auto& bNode : item["buttons"]) {
                const InputButton parsed = inputButtonFromName(bNode.as<std::string>("None"));
                if (parsed != InputButton::None) btns.push_back(parsed);
            }
            bindAction(act, std::move(btns));
        }
        return !orderedBindings_.empty();
    } catch (...) {
        return false;
    }
}

bool GameplayInputSystem::saveBindingsFile(const std::string& path) const {
    if (const auto parent = std::filesystem::path(path).parent_path(); !parent.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(parent, ec);
    }
    std::ofstream out(path);
    if (!out) return false;
    out << bindingsToYaml();
    return out.good();
}

bool GameplayInputSystem::loadBindingsFile(const std::string& path) {
    std::ifstream in(path);
    if (!in && !std::filesystem::path(path).is_absolute()) {
        in.open("../" + path);
    }
    if (!in) return false;
    const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return bindingsFromYaml(content);
}

} // namespace sakura
