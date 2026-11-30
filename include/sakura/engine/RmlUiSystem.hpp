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
    // CJK / non-ASCII coverage: codepoints lazily packed into the 512+ glyph band.
    std::uint32_t unicodeGlyphsPacked{0};
    std::uint32_t unicodeFontFacesLoaded{0};
    bool documentLoaded{false};
};

// Hardware GPU 2D vertex/index/scissor stream exported directly from Rml::RenderInterface
// so the exact same RmlUi layout & CSS transforms feed VulkanRenderer (rmlui_2d.{vert,frag})
// and SoftwareRenderer identically!
struct RmlGpuVertex {
    float posPx[2]{0.0f, 0.0f};       // post-CSS-transform screen-space position in pixels
    float uv[2]{0.0f, 0.0f};          // [0..1] glyph atlas or sprite UV
    std::uint8_t colorPremul[4]{255, 255, 255, 255}; // RGBA8 premultiplied vertex color
};

struct RmlGpuDrawCommand {
    std::uint32_t indexOffset{0};
    std::uint32_t indexCount{0};
    std::uint64_t textureHandle{0};   // 0 = solid untextured CSS quad
    std::int32_t scissorX{0};
    std::int32_t scissorY{0};
    std::uint32_t scissorW{0};
    std::uint32_t scissorH{0};
};

struct RmlGpuTextureDesc {
    std::uint64_t textureHandle{0};
    std::uint32_t width{0};
    std::uint32_t height{0};
    const std::uint8_t* rgbaPremulPixels{nullptr};
};

struct RmlGpuDrawStream {
    std::uint32_t viewportWidth{1920};
    std::uint32_t viewportHeight{1080};
    float dpRatio{1.0f};
    std::vector<RmlGpuVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<RmlGpuDrawCommand> commands;
    std::vector<RmlGpuTextureDesc> boundTextures;

    void clear() noexcept {
        vertices.clear();
        indices.clear();
        commands.clear();
        boundTextures.clear();
    }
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

    // Captures indexed 2D draw batches + scissor rectangles + RGBA8 glyph atlases for VulkanRenderer
    void captureGpuDrawStream(RmlGpuDrawStream& outStream, std::uint32_t fbWidth, std::uint32_t fbHeight);
    void setDensityIndependentPixelRatio(float dpRatio);

    RmlUiRenderStats stats() const noexcept;

    // Names of the loaded non-ASCII faces (Noto Sans JP/SC/KR subsets), for diagnostics.
    std::vector<std::string> unicodeFaceNames() const;

    // Tells the font engine which regional Han shapes to prefer ("ja" / "zh" / "ko").
    // Shared ideographs exist in all three faces; the hint picks which one wins so a
    // Japanese table does not silently render with Simplified Chinese glyph forms.
    static void setUnicodeLanguageHint(const std::string& langCode);

    // Shared runtime hooks used by RmlGameUiSuite so multiple Rml::Context instances share
    // the singleton SystemInterface, Phosphor-enabled FontEngine, and premultiplied RenderInterface
    static bool ensureGlobalRuntimeInitialized(double elapsedSeconds = 0.0);
    static std::uint32_t nextContextId() noexcept;
    static void renderExternalContextOnto(void* rmlContextPtr, renderer::ImageRGBA8& targetImage,
                                          RmlUiRenderStats& outStats);
    static void captureExternalContextGpuStream(void* rmlContextPtr, RmlGpuDrawStream& outStream,
                                                std::uint32_t fbWidth, std::uint32_t fbHeight,
                                                RmlUiRenderStats& outStats);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sakura
