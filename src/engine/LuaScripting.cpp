#include "sakura/engine/LuaScripting.hpp"
#include "sakura/engine/DialogueSystem.hpp"
#include "sakura/engine/GameFlowAndPrefabs.hpp"
#include "sakura/engine/GameplayInput.hpp"
#include "sakura/engine/RmlGameUiSuite.hpp"

#include <fstream>
#include <sstream>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

namespace sakura {

namespace {

constexpr const char* kEngineRegistryKey = "SakuraLuaEnginePtr";

LuaScriptEngine* getEngine(lua_State* L) {
    lua_getfield(L, LUA_REGISTRYINDEX, kEngineRegistryKey);
    auto* eng = static_cast<LuaScriptEngine*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return eng;
}

const char* kWickedLuaCoroutinesBootstrap = R"LUA(
-- Ported from Wicked Engine's wiLua_Globals.h coroutine & signal scheduler
WAITING_ON_TIME = {}
WAITING_ON_SIGNAL = {}
CURRENT_TIME = 0.0
DELTA_TIME = 0.0166667

function len(T)
    local count = 0
    for _ in pairs(T) do count = count + 1 end
    return count
end

function waitSeconds(seconds)
    local co = coroutine.running()
    assert(co ~= nil, "waitSeconds() must be called inside runProcess() coroutine!")
    WAITING_ON_TIME[co] = CURRENT_TIME + seconds
    return coroutine.yield(co)
end

function waitSignal(sigName)
    local co = coroutine.running()
    assert(co ~= nil, "waitSignal() must be called inside runProcess() coroutine!")
    if WAITING_ON_SIGNAL[sigName] == nil then
        WAITING_ON_SIGNAL[sigName] = {}
    end
    table.insert(WAITING_ON_SIGNAL[sigName], co)
    return coroutine.yield(co)
end

function signal(sigName)
    local list = WAITING_ON_SIGNAL[sigName]
    if list ~= nil then
        WAITING_ON_SIGNAL[sigName] = nil
        for _, co in ipairs(list) do
            local ok, err = coroutine.resume(co)
            if not ok then backlog_post("[Lua Signal Error] " .. tostring(err)) end
        end
    end
end

function wakeUpWaitingThreads(dt)
    DELTA_TIME = dt
    CURRENT_TIME = CURRENT_TIME + dt
    local wake = {}
    for co, t in pairs(WAITING_ON_TIME) do
        if t <= CURRENT_TIME then
            table.insert(wake, co)
        end
    end
    for _, co in ipairs(wake) do
        WAITING_ON_TIME[co] = nil
        local ok, err = coroutine.resume(co)
        if not ok then backlog_post("[Lua Coroutine Error] " .. tostring(err)) end
    end
end

function runProcess(func)
    local co = coroutine.create(func)
    local ok, err = coroutine.resume(co)
    if not ok then backlog_post("[Lua Process Error] " .. tostring(err)) end
    return ok, co
end

function killProcesses()
    WAITING_ON_TIME = {}
    WAITING_ON_SIGNAL = {}
end

function getDeltaTime()
    return DELTA_TIME
end
)LUA";

anime::ExpressionPreset presetFromName(const std::string& s) noexcept {
    if (s == "Happy" || s == "happy") return anime::ExpressionPreset::Happy;
    if (s == "Angry" || s == "angry") return anime::ExpressionPreset::Angry;
    if (s == "Sad" || s == "sad") return anime::ExpressionPreset::Sad;
    if (s == "Relaxed" || s == "relaxed") return anime::ExpressionPreset::Relaxed;
    if (s == "Surprised" || s == "surprised") return anime::ExpressionPreset::Surprised;
    if (s == "Blink" || s == "blink") return anime::ExpressionPreset::Blink;
    if (s == "Aa") return anime::ExpressionPreset::Aa;
    if (s == "Ih") return anime::ExpressionPreset::Ih;
    if (s == "Uu" || s == "Ou") return anime::ExpressionPreset::Ou;
    if (s == "Ee") return anime::ExpressionPreset::Ee;
    if (s == "Oh") return anime::ExpressionPreset::Oh;
    return anime::ExpressionPreset::Neutral;
}

} // namespace

void BackLog::post(BackLogLevel level, const std::string& msg, float timeSec) {
    if (entries_.size() > 512u) {
        entries_.erase(entries_.begin(), entries_.begin() + 64);
    }
    entries_.push_back(BackLogEntry{level, timeSec, msg});
}

LuaScriptEngine::LuaScriptEngine() {
    L_ = luaL_newstate();
    luaL_openlibs(L_);

    lua_pushlightuserdata(L_, this);
    lua_setfield(L_, LUA_REGISTRYINDEX, kEngineRegistryKey);

    installGlobalsAndBindings();
    backlog_.post(BackLogLevel::Lua, "Initialized Lua 5.4.7 VM + Wicked coroutine scheduler (runProcess/waitSeconds/signal).", 0.0f);
}

LuaScriptEngine::~LuaScriptEngine() {
    if (L_ != nullptr) {
        lua_close(L_);
        L_ = nullptr;
    }
}

void LuaScriptEngine::installGlobalsAndBindings() {
    auto reg = [&](const char* name, lua_CFunction fn) {
        lua_register(L_, name, fn);
    };

    reg("backlog_post", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        if (self == nullptr) return 0;
        const int n = lua_gettop(L);
        std::ostringstream oss;
        for (int i = 1; i <= n; ++i) {
            if (i > 1) oss << " ";
            oss << luaL_tolstring(L, i, nullptr);
            lua_pop(L, 1);
        }
        self->backlog_.post(BackLogLevel::Lua, oss.str(), self->elapsed_);
        return 0;
    });

    reg("CreateEntity", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* name = luaL_optstring(L, 1, "LuaEntity");
        if (self != nullptr && self->bindings_.ecs != nullptr) {
            const Entity e = self->bindings_.ecs->createEntity(name);
            lua_pushinteger(L, static_cast<lua_Integer>(e));
            return 1;
        }
        lua_pushinteger(L, 0);
        return 1;
    });

    reg("SetEntityPosition", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const auto entity = static_cast<Entity>(luaL_checkinteger(L, 1));
        const float x = static_cast<float>(luaL_checknumber(L, 2));
        const float y = static_cast<float>(luaL_checknumber(L, 3));
        const float z = static_cast<float>(luaL_checknumber(L, 4));
        if (self != nullptr && self->bindings_.ecs != nullptr) {
            if (auto* tr = self->bindings_.ecs->transforms.get(entity)) {
                tr->translationLocal = {x, y, z};
                tr->setDirty(true);
            }
        }
        return 0;
    });

    reg("GetEntityPosition", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const auto entity = static_cast<Entity>(luaL_checkinteger(L, 1));
        if (self != nullptr && self->bindings_.ecs != nullptr) {
            if (const auto* tr = self->bindings_.ecs->transforms.get(entity)) {
                lua_pushnumber(L, tr->translationLocal.x);
                lua_pushnumber(L, tr->translationLocal.y);
                lua_pushnumber(L, tr->translationLocal.z);
                return 3;
            }
        }
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 3;
    });

    reg("SetExpressionWeight", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* name = luaL_checkstring(L, 1);
        const float w = static_cast<float>(luaL_checknumber(L, 2));
        if (self != nullptr && self->bindings_.animeRig != nullptr) {
            self->bindings_.animeRig->expressions.setPresetWeight(presetFromName(name), w);
        }
        return 0;
    });

    reg("SetLookAtTarget", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const float x = static_cast<float>(luaL_checknumber(L, 1));
        const float y = static_cast<float>(luaL_checknumber(L, 2));
        const float z = static_cast<float>(luaL_checknumber(L, 3));
        if (self != nullptr && self->bindings_.animeRig != nullptr) {
            self->bindings_.animeRig->humanoid.lookAtTarget = {x, y, z};
            self->bindings_.animeRig->humanoid.lookAtEnabled = true;
        }
        return 0;
    });

    reg("BurstParticles", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const int idx = static_cast<int>(luaL_optinteger(L, 1, 0));
        const int count = static_cast<int>(luaL_optinteger(L, 2, 24));
        if (self != nullptr && self->bindings_.emitters != nullptr &&
            idx >= 0 && static_cast<std::size_t>(idx) < self->bindings_.emitters->size()) {
            auto& em = (*self->bindings_.emitters)[static_cast<std::size_t>(idx)];
            em.burst(count, em.emitterPosition);
        }
        return 0;
    });

    reg("PlaySoundInstance", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const int instId = static_cast<int>(luaL_optinteger(L, 1, 0));
        if (self != nullptr && self->bindings_.audio != nullptr) {
            self->bindings_.audio->play(instId);
        }
        return 0;
    });

    reg("SetWind", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const float wx = static_cast<float>(luaL_checknumber(L, 1));
        const float wy = static_cast<float>(luaL_checknumber(L, 2));
        const float wz = static_cast<float>(luaL_checknumber(L, 3));
        const float spd = static_cast<float>(luaL_optnumber(L, 4, 1.5));
        if (self != nullptr && self->bindings_.weather != nullptr) {
            self->bindings_.weather->windDirection = normalize(Vec3{wx, wy, wz});
            self->bindings_.weather->windSpeed = spd;
        }
        return 0;
    });

    reg("SendNetworkEvent", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* msg = luaL_checkstring(L, 1);
        if (self != nullptr && self->bindings_.onNetworkSend) {
            self->bindings_.onNetworkSend(msg);
        }
        return 0;
    });

    reg("SetEmotion", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const std::string name = luaL_checkstring(L, 1);
        anime::ExpressionPreset p = anime::ExpressionPreset::Neutral;
        if (name == "Happy") p = anime::ExpressionPreset::Happy;
        else if (name == "Angry") p = anime::ExpressionPreset::Angry;
        else if (name == "Sad") p = anime::ExpressionPreset::Sad;
        else if (name == "Relaxed") p = anime::ExpressionPreset::Relaxed;
        else if (name == "Surprised") p = anime::ExpressionPreset::Surprised;
        if (self != nullptr) {
            if (self->bindings_.animeRig != nullptr) {
                self->bindings_.animeRig->expressions.clearEmotionWeights();
                if (p != anime::ExpressionPreset::Neutral) {
                    self->bindings_.animeRig->expressions.setWeight(p, 0.92f);
                }
            }
            if (self->bindings_.rmlSuite != nullptr) {
                self->bindings_.rmlSuite->selectExpressionPreset(p);
            }
        }
        return 0;
    });

    reg("ui_notify", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* msg = luaL_checkstring(L, 1);
        if (self != nullptr) {
            self->backlog_.post(BackLogLevel::Lua, std::string("[RmlUi Toast] ") + msg, self->elapsed_);
            if (self->bindings_.rmlSuite != nullptr) {
                self->bindings_.rmlSuite->setToastNotification(msg);
            }
        }
        return 0;
    });

    reg("RmlSetToast", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* msg = luaL_checkstring(L, 1);
        if (self != nullptr && self->bindings_.rmlSuite != nullptr) {
            self->bindings_.rmlSuite->setToastNotification(msg);
        }
        return 0;
    });

    reg("RmlSetScreen", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* name = luaL_checkstring(L, 1);
        bool ok = false;
        if (self != nullptr && self->bindings_.rmlSuite != nullptr) {
            ok = self->bindings_.rmlSuite->setScreenByName(name);
        }
        lua_pushboolean(L, ok ? 1 : 0);
        return 1;
    });

    reg("RmlGetScreen", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        if (self != nullptr && self->bindings_.rmlSuite != nullptr) {
            lua_pushstring(L, RmlGameUiSuite::screenName(self->bindings_.rmlSuite->currentScreen()));
        } else {
            lua_pushstring(L, "None");
        }
        return 1;
    });

    reg("RmlDispatch", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* cmd = luaL_checkstring(L, 1);
        bool ok = false;
        if (self != nullptr && self->bindings_.rmlSuite != nullptr) {
            ok = self->bindings_.rmlSuite->dispatchAction(cmd);
        }
        lua_pushboolean(L, ok ? 1 : 0);
        return 1;
    });

    reg("RmlSetStat", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* key = luaL_checkstring(L, 1);
        const int val = static_cast<int>(luaL_checkinteger(L, 2));
        if (self != nullptr && self->bindings_.rmlSuite != nullptr) {
            self->bindings_.rmlSuite->setStatValue(key, val);
        }
        return 0;
    });

    reg("RmlGetStat", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* key = luaL_checkstring(L, 1);
        int val = 0;
        if (self != nullptr && self->bindings_.rmlSuite != nullptr) {
            val = self->bindings_.rmlSuite->getStatValue(key);
        }
        lua_pushinteger(L, val);
        return 1;
    });

    reg("DialogueStart", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        if (self != nullptr && self->bindings_.dialogue != nullptr) {
            self->bindings_.dialogue->startFromBeginning(self);
        }
        return 0;
    });

    reg("DialogueAdvance", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        if (self != nullptr && self->bindings_.dialogue != nullptr) {
            self->bindings_.dialogue->advance(self);
        }
        return 0;
    });

    reg("DialogueChoose", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const int idx = static_cast<int>(luaL_checkinteger(L, 1));
        bool ok = false;
        if (self != nullptr && self->bindings_.dialogue != nullptr && idx >= 0) {
            ok = self->bindings_.dialogue->selectChoice(static_cast<std::size_t>(idx), self);
        }
        lua_pushboolean(L, ok ? 1 : 0);
        return 1;
    });

    reg("DialogueSetFlag", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* key = luaL_checkstring(L, 1);
        const int val = static_cast<int>(luaL_checkinteger(L, 2));
        if (self != nullptr && self->bindings_.dialogue != nullptr) {
            self->bindings_.dialogue->setVariable(key, val);
        }
        return 0;
    });

    reg("DialogueGetFlag", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* key = luaL_checkstring(L, 1);
        int val = 0;
        if (self != nullptr && self->bindings_.dialogue != nullptr) {
            val = self->bindings_.dialogue->getVariable(key, 0);
        }
        lua_pushinteger(L, val);
        return 1;
    });

    reg("GetLocalized", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* key = luaL_checkstring(L, 1);
        const char* fb = luaL_optstring(L, 2, "");
        if (self != nullptr && self->localization_ != nullptr) {
            const std::string res = self->localization_->get(key, fb);
            lua_pushlstring(L, res.data(), res.size());
        } else {
            lua_pushstring(L, fb[0] != '\0' ? fb : key);
        }
        return 1;
    });

    reg("SetLanguage", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* code = luaL_checkstring(L, 1);
        bool ok = false;
        if (self != nullptr && self->localization_ != nullptr) {
            ok = self->localization_->setActiveLanguage(code);
            if (ok && self->eventBus_ != nullptr) {
                self->eventBus_->publish(GameEvent{"OnLanguageChanged", code, 0, 0.0f, {}});
            }
        }
        lua_pushboolean(L, ok ? 1 : 0);
        return 1;
    });

    // Install wiInput_BindLua-style `input.*` table, `scene.*` table, and `event.*` table
    lua_newtable(L_);
    auto regTableFn = [&](const char* field, lua_CFunction fn) {
        lua_pushcfunction(L_, fn);
        lua_setfield(L_, -2, field);
    };
    regTableFn("Press", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* act = luaL_checkstring(L, 1);
        lua_pushboolean(L, (self && self->gameplayInput_ && self->gameplayInput_->actionPress(act)) ? 1 : 0);
        return 1;
    });
    regTableFn("Down", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* act = luaL_checkstring(L, 1);
        lua_pushboolean(L, (self && self->gameplayInput_ && self->gameplayInput_->actionDown(act)) ? 1 : 0);
        return 1;
    });
    regTableFn("Hold", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* act = luaL_checkstring(L, 1);
        const auto frames = static_cast<std::uint32_t>(luaL_optinteger(L, 2, 18));
        const bool cont = lua_toboolean(L, 3) != 0;
        lua_pushboolean(L, (self && self->gameplayInput_ && self->gameplayInput_->actionHold(act, frames, cont)) ? 1 : 0);
        return 1;
    });
    regTableFn("Release", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* act = luaL_checkstring(L, 1);
        lua_pushboolean(L, (self && self->gameplayInput_ && self->gameplayInput_->actionRelease(act)) ? 1 : 0);
        return 1;
    });
    regTableFn("BufferedPress", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* act = luaL_checkstring(L, 1);
        const auto win = static_cast<std::uint32_t>(luaL_optinteger(L, 2, 8));
        lua_pushboolean(L, (self && self->gameplayInput_ && self->gameplayInput_->consumeBufferedAction(act, win)) ? 1 : 0);
        return 1;
    });
    regTableFn("GetMoveAxis", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const Vec2 mv = (self && self->gameplayInput_) ? self->gameplayInput_->moveAxis() : Vec2{0.0f, 0.0f};
        lua_pushnumber(L, mv.x);
        lua_pushnumber(L, mv.y);
        return 2;
    });
    regTableFn("GetLookDelta", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const Vec2 lk = (self && self->gameplayInput_) ? self->gameplayInput_->lookDelta() : Vec2{0.0f, 0.0f};
        lua_pushnumber(L, lk.x);
        lua_pushnumber(L, lk.y);
        return 2;
    });
    lua_setglobal(L_, "input");

    lua_newtable(L_);
    regTableFn("Instantiate", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* pref = luaL_checkstring(L, 1);
        const float x = static_cast<float>(luaL_optnumber(L, 2, 0.0));
        const float y = static_cast<float>(luaL_optnumber(L, 3, 0.0));
        const float z = static_cast<float>(luaL_optnumber(L, 4, 0.0));
        std::uint32_t ent = 0u;
        if (self != nullptr && self->instantiateCb_) {
            ent = self->instantiateCb_(pref, x, y, z);
        }
        lua_pushinteger(L, static_cast<lua_Integer>(ent));
        return 1;
    });
    lua_setglobal(L_, "scene");

    lua_newtable(L_);
    regTableFn("Fire", [](lua_State* L) -> int {
        LuaScriptEngine* self = getEngine(L);
        const char* name = luaL_checkstring(L, 1);
        const char* payload = luaL_optstring(L, 2, "");
        const int iv = static_cast<int>(luaL_optinteger(L, 3, 0));
        if (self != nullptr && self->eventBus_ != nullptr) {
            self->eventBus_->publish(GameEvent{name, payload, iv, 0.0f, {}});
        }
        return 0;
    });
    lua_setglobal(L_, "event");

    runText(kWickedLuaCoroutinesBootstrap, "=wiLua_Globals");
}

void LuaScriptEngine::installGameplayExtensions(
    GameplayInputSystem* input,
    EventBus* eventBus,
    LocalizationSystem* localization,
    std::function<std::uint32_t(const std::string&, float, float, float)> instantiateCallback) {
    gameplayInput_ = input;
    eventBus_ = eventBus;
    localization_ = localization;
    instantiateCb_ = std::move(instantiateCallback);

    if (eventBus_ != nullptr) {
        eventBus_->setGlobalLuaBridge([this](const GameEvent& ev) {
            if (L_ == nullptr) return;
            lua_getglobal(L_, "OnGameEvent");
            if (lua_isfunction(L_, -1)) {
                lua_pushlstring(L_, ev.name.data(), ev.name.size());
                lua_pushlstring(L_, ev.payload.data(), ev.payload.size());
                lua_pushinteger(L_, ev.intParam);
                if (lua_pcall(L_, 3, 0, 0) != LUA_OK) {
                    lua_pop(L_, 1);
                }
            } else {
                lua_pop(L_, 1);
            }
        });
    }
}

bool LuaScriptEngine::runText(const std::string& script, const std::string& chunkName) {
    if (L_ == nullptr) return false;
    if (luaL_loadbuffer(L_, script.data(), script.size(), chunkName.c_str()) != LUA_OK) {
        const char* err = lua_tostring(L_, -1);
        backlog_.post(BackLogLevel::Error, std::string("[Lua Compile Error] ") + (err ? err : "unknown"), elapsed_);
        lua_pop(L_, 1);
        return false;
    }
    if (lua_pcall(L_, 0, LUA_MULTRET, 0) != LUA_OK) {
        const char* err = lua_tostring(L_, -1);
        backlog_.post(BackLogLevel::Error, std::string("[Lua Runtime Error] ") + (err ? err : "unknown"), elapsed_);
        lua_pop(L_, 1);
        return false;
    }
    return true;
}

bool LuaScriptEngine::runFile(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        backlog_.post(BackLogLevel::Error, "[Lua] Could not open script file: " + path, elapsed_);
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return runText(ss.str(), "@" + path);
}

void LuaScriptEngine::setDeltaTime(double dt) {
    deltaTime_ = dt;
}

void LuaScriptEngine::update(float dt) {
    elapsed_ += dt;
    deltaTime_ = dt;
    if (L_ == nullptr) return;

    lua_getglobal(L_, "wakeUpWaitingThreads");
    if (lua_isfunction(L_, -1)) {
        lua_pushnumber(L_, dt);
        if (lua_pcall(L_, 1, 0, 0) != LUA_OK) {
            const char* err = lua_tostring(L_, -1);
            backlog_.post(BackLogLevel::Error, err ? err : "wakeUpWaitingThreads failed", elapsed_);
            lua_pop(L_, 1);
        }
    } else {
        lua_pop(L_, 1);
    }
}

void LuaScriptEngine::fixedUpdate() {
    signal("wicked_fixed_update");
}

void LuaScriptEngine::signal(const std::string& signalName) {
    if (L_ == nullptr) return;
    lua_getglobal(L_, "signal");
    if (lua_isfunction(L_, -1)) {
        lua_pushstring(L_, signalName.c_str());
        if (lua_pcall(L_, 1, 0, 0) != LUA_OK) {
            lua_pop(L_, 1);
        }
    } else {
        lua_pop(L_, 1);
    }
}

void LuaScriptEngine::killProcesses() {
    runText("killProcesses()", "=killProcesses");
}

bool LuaScriptEngine::invokeRmlEventCallback(const std::string& eventName, const std::string& payload) {
    if (L_ == nullptr) return false;
    lua_getglobal(L_, "OnRmlUiEvent");
    if (!lua_isfunction(L_, -1)) {
        lua_pop(L_, 1);
        return false;
    }
    lua_pushstring(L_, eventName.c_str());
    lua_pushstring(L_, payload.c_str());
    if (lua_pcall(L_, 2, 0, 0) != LUA_OK) {
        const char* err = lua_tostring(L_, -1);
        backlog_.post(BackLogLevel::Error, std::string("[OnRmlUiEvent Error] ") + (err ? err : "unknown"), elapsed_);
        lua_pop(L_, 1);
        return false;
    }
    return true;
}

void LuaScriptEngine::updateScriptComponents(std::vector<ScriptComponent>& scripts, float /*dt*/) {
    for (ScriptComponent& sc : scripts) {
        if (!sc.isPlaying()) continue;
        if (sc.isPlayOnce() && sc.hasExecutedOnce) {
            sc.stop();
            continue;
        }
        if (sc.pid == 0u) {
            sc.pid = generatePID();
        }
        if (!sc.sourceCode.empty()) {
            runText(sc.sourceCode, "=" + sc.name);
        } else if (!sc.filename.empty()) {
            runFile(sc.filename);
        }
        sc.hasExecutedOnce = true;
        if (sc.isPlayOnce()) {
            sc.stop();
        }
    }
}

std::string LuaScriptEngine::makeDefaultSakuraStartupScript() {
    return R"LUA(-- SakuraEngine Shrine Director Script (Wicked wiLua API)
backlog_post("[SakuraDirector] Booting Shrine Stage choreography coroutine...")

runProcess(function()
    SetExpressionWeight("Happy", 0.78)
    SetWind(1.0, 0.10, 0.28, 1.45)
    BurstParticles(1, 32)
    SendNetworkEvent("RPC:SpiritSlashReady")
    waitSeconds(0.25)
    backlog_post("[SakuraDirector] Coroutine resumed after 0.25s: triggering voice & blossom gust!")
    PlaySoundInstance(0)
    BurstParticles(0, 20)
end)
)LUA";
}

} // namespace sakura
