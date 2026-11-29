#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sakura/anime/WickedAnimeRig.hpp"
#include "sakura/engine/AudioSystem.hpp"
#include "sakura/engine/ECSAnimation.hpp"
#include "sakura/engine/VFXSystem.hpp"

struct lua_State;

namespace sakura {

class RmlGameUiSuite;
class DialogueGraphSystem;
class GameplayInputSystem;
class EventBus;
class LocalizationSystem;

enum class BackLogLevel : std::uint32_t {
    Info = 0,
    Lua,
    Audio,
    Network,
    Packager,
    Warning,
    Error,
};

struct BackLogEntry {
    BackLogLevel level = BackLogLevel::Info;
    float timestamp = 0.0f;
    std::string message;
};

// Port of Wicked Engine's wi::backlog console
class BackLog {
public:
    void post(BackLogLevel level, const std::string& msg, float timeSec = 0.0f);
    void clear() { entries_.clear(); }
    const std::vector<BackLogEntry>& entries() const noexcept { return entries_; }

private:
    std::vector<BackLogEntry> entries_;
};

// Port of Wicked Engine's wi::scene::ScriptComponent
struct ScriptComponent {
    enum Flags : std::uint32_t {
        EMPTY     = 0u,
        PLAYING   = 1u << 0u,
        PLAY_ONCE = 1u << 1u,
    };

    std::string name = "SakuraBehavior.lua";
    std::string filename;
    std::string sourceCode;
    std::uint32_t flags = PLAYING;
    std::uint32_t pid = 0u;
    bool hasExecutedOnce = false;

    bool isPlaying() const noexcept { return (flags & PLAYING) != 0u; }
    bool isPlayOnce() const noexcept { return (flags & PLAY_ONCE) != 0u; }
    void play() noexcept { flags |= PLAYING; hasExecutedOnce = false; }
    void stop() noexcept { flags &= ~PLAYING; }
};

struct LuaEngineBindings {
    ECSWorld* ecs = nullptr;
    anime::WickedAnimeRig* animeRig = nullptr;
    AudioEngine* audio = nullptr;
    WeatherComponent* weather = nullptr;
    std::vector<EmittedParticleSystem>* emitters = nullptr;
    RmlGameUiSuite* rmlSuite = nullptr;
    DialogueGraphSystem* dialogue = nullptr;
    std::function<void(const std::string&)> onNetworkSend;
};

// Port of Wicked Engine's wi::lua (backed by real Lua 5.4.7 + coroutine scheduler)
class LuaScriptEngine {
public:
    LuaScriptEngine();
    ~LuaScriptEngine();

    LuaScriptEngine(const LuaScriptEngine&) = delete;
    LuaScriptEngine& operator=(const LuaScriptEngine&) = delete;

    void setBindings(const LuaEngineBindings& bindings) { bindings_ = bindings; }
    BackLog& backlog() noexcept { return backlog_; }
    const BackLog& backlog() const noexcept { return backlog_; }

    bool runText(const std::string& script, const std::string& chunkName = "=console");
    bool runFile(const std::string& path);

    void setDeltaTime(double dt);
    void update(float dt);
    void fixedUpdate();
    void signal(const std::string& signalName);
    void killProcesses();

    // Two-way RmlUi -> Lua event callback bridge (invokes Lua global OnRmlUiEvent(eventName, payload))
    bool invokeRmlEventCallback(const std::string& eventName, const std::string& payload);

    // v0.7.0 Game #1 Extensions: wiInput_BindLua (input.*), scene.Instantiate, event.Fire & Localization
    void installGameplayExtensions(
        GameplayInputSystem* input,
        EventBus* eventBus,
        LocalizationSystem* localization,
        std::function<std::uint32_t(const std::string&, float, float, float)> instantiateCallback);

    std::uint32_t generatePID() noexcept { return nextPid_++; }
    void updateScriptComponents(std::vector<ScriptComponent>& scripts, float dt);

    static std::string makeDefaultSakuraStartupScript();

    lua_State* state() noexcept { return L_; }

private:
    void installGlobalsAndBindings();

    lua_State* L_ = nullptr;
    BackLog backlog_;
    LuaEngineBindings bindings_{};
    GameplayInputSystem* gameplayInput_ = nullptr;
    EventBus* eventBus_ = nullptr;
    LocalizationSystem* localization_ = nullptr;
    std::function<std::uint32_t(const std::string&, float, float, float)> instantiateCb_;
    double deltaTime_ = 1.0 / 60.0;
    float elapsed_ = 0.0f;
    std::uint32_t nextPid_ = 1u;
};

} // namespace sakura
