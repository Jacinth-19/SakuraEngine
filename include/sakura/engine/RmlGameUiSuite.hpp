#pragma once

#include "sakura/anime/WickedAnimeRig.hpp"
#include "sakura/engine/DialogueSystem.hpp"
#include "sakura/engine/ProfilerYaml.hpp"
#include "sakura/engine/RmlUiSystem.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sakura {

class LuaScriptEngine;

enum class GameUiScreen : std::uint32_t {
    CombatHud = 0,
    TitleStart = 1,
    ChaptersBriefs = 2,
    PauseSettings = 3,
    CharacterInventory = 4,
    DialogueVN = 5,
    Credits = 6,
    ExitConfirm = 7,
};

class RmlGameUiSuite {
public:
    RmlGameUiSuite();
    ~RmlGameUiSuite();

    RmlGameUiSuite(const RmlGameUiSuite&) = delete;
    RmlGameUiSuite& operator=(const RmlGameUiSuite&) = delete;

    bool initialize(int width, int height,
                    const std::string& suiteRmlPath = "assets/ui/sakura_suite.rml",
                    const std::string& gameDbYamlPath = "assets/config/game_ui_suite.yaml");

    void attachSystems(LuaScriptEngine* lua, DialogueGraphSystem* dialogue, anime::WickedAnimeRig* rig) noexcept;

    void resizeViewport(int width, int height);

    // Screen navigation (usable from C++, RmlUi click events, and Lua 5.4 scripts)
    void setScreen(GameUiScreen screen);
    bool setScreenByName(const std::string& name);
    GameUiScreen currentScreen() const noexcept;
    static const char* screenName(GameUiScreen s) noexcept;

    // Two-way command dispatcher (invoked by RmlUi data-event-click AND Lua RmlDispatch)
    bool dispatchAction(const std::string& actionCmd);

    // Combat HUD & Toast state mutators (usable from Lua & C++)
    void setCombatStats(int hp, int maxHp, int spirit, int comboHits, const std::string& comboRank = {});
    void setToastNotification(const std::string& message);
    int getStatValue(const std::string& key) const noexcept;
    void setStatValue(const std::string& key, int val);

    void selectChapter(std::size_t index);
    std::size_t selectedChapterIndex() const noexcept;
    bool toggleEquipItem(const std::string& itemId);
    void selectExpressionPreset(anime::ExpressionPreset preset);

    // Tick animations (trailing white damage bar, spirit pulse, dialogue typewriter, toast fade) & sync DataModel
    void tickAndSync(float dt, float elapsedSeconds);

    // Input forwarding
    void processMouseMove(int x, int y);
    void processMouseButtonDown(int buttonIndex);
    void processMouseButtonUp(int buttonIndex);

    // Render active screen onto RGBA8 framebuffer
    void renderOnto(renderer::ImageRGBA8& targetImage);

    // Export hardware-ready 2D vertex/index/scissor batches for VulkanRenderer (rmlui_2d.{vert,frag})
    void captureGpuDrawStream(RmlGpuDrawStream& outStream, std::uint32_t fbWidth, std::uint32_t fbHeight);
    void setDensityIndependentPixelRatio(float dpRatio);

    // Apply live multi-language string lookup (wiLocalization -> RmlUi DataModel)
    void applyLocalizedStrings(
        const std::function<std::string(const std::string& key, const std::string& fallback)>& lookupFn);

    const GameSuiteDatabase& database() const noexcept;
    GameSuiteDatabase& databaseMut() noexcept;
    bool saveDatabaseYaml(const std::string& path = "assets/config/game_ui_suite.yaml") const;

    RmlUiRenderStats stats() const noexcept;
    std::uint32_t luaDispatchedEventsCount() const noexcept;
    bool exitConfirmed() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sakura
