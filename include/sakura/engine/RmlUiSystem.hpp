#pragma once

#include "sakura/core/Math.hpp"
#include "sakura/renderer/SoftwareRenderer.hpp"

#include <cstdint>
#include <memory>
#include <string>

namespace sakura {

struct AnimeHudDataModel {
    std::string heroineName{"VICTORIA RUBIN"};
    std::string stageTitle{"VERMILION TORII HIGHLANDS"};
    std::string animState{"HeavyFinisher_Smear"};
    int hp{920};
    int maxHp{1000};
    int spirit{86};
    int comboHits{14};
    std::string comboRank{"S++ // SAKURA TEMPEST"};
    std::string bvhRaysStatus{"BVH Ray-Traced Shadows + RTAO + Hi-Z MDI"};
    std::string physicsNavStatus{"Jolt Physics v5 + NavMesh Funnel A*"};
    std::string netRollbackStatus{"GGPO Rollback 0f Delay // miniaudio + Ogg"};
    bool showDialogue{true};
    std::string dialogueSpeaker{"VICTORIA RUBIN"};
    std::string dialogueLine{"\"All shrine barriers cleared! Hybrid BVH rays, Jolt rigid bodies, and RmlUi HUD locked at 60 FPS!\""};
};

struct RmlUiRenderStats {
    std::uint32_t drawCalls{0};
    std::uint32_t trianglesSubmitted{0};
    std::uint32_t fontGlyphAtlases{0};
    bool documentLoaded{false};
};

class RmlUiSystem {
public:
    RmlUiSystem();
    ~RmlUiSystem();

    RmlUiSystem(const RmlUiSystem&) = delete;
    RmlUiSystem& operator=(const RmlUiSystem&) = delete;

    bool initialize(int width, int height, const std::string& rmlDocumentPath = "assets/ui/sakura_hud.rml");
    void resizeViewport(int width, int height);

    // Updates bound DataModel variables & re-evaluates RmlUi CSS/Flexbox layout
    void updateDataModel(const AnimeHudDataModel& model, float elapsedSeconds);

    // Interactive input forwarding for Walnut / GLFW / Win32
    void processMouseMove(int x, int y);
    void processMouseButtonDown(int buttonIndex);
    void processMouseButtonUp(int buttonIndex);

    // Composites the live RmlUi Context onto an RGBA8 framebuffer (premultiplied alpha over scene)
    void renderOverlayOnto(renderer::ImageRGBA8& targetImage);

    RmlUiRenderStats stats() const noexcept;

    // Shared runtime hooks used by RmlGameUiSuite so multiple Rml::Context instances share
    // the singleton SystemInterface, Phosphor-enabled FontEngine, and premultiplied RenderInterface
    static bool ensureGlobalRuntimeInitialized(double elapsedSeconds = 0.0);
    static std::uint32_t nextContextId() noexcept;
    static void renderExternalContextOnto(void* rmlContextPtr, renderer::ImageRGBA8& targetImage,
                                          RmlUiRenderStats& outStats);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sakura
