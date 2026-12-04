#include "sakura/editor/ScatterAndHistory.hpp"
#include "sakura/editor/SakuraWalnutEditor.hpp"

#include <cctype>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <numbers>

#include "imgui.h"
#include "imgui_internal.h"
#include "imnodes.h"

namespace sakura::editor {

namespace {

// Builds a smooth UV-mapped sphere mesh for 3D ShaderGraph / Material live lookdev in the Scene!
MeshData buildSmoothUvSphereMesh(float radius = 0.34f, int rings = 20, int sectors = 28) {
    MeshData m{};
    m.name = "ShaderMaterialOrbMesh";
    for (int r = 0; r <= rings; ++r) {
        const float v = static_cast<float>(r) / static_cast<float>(rings);
        const float phi = v * std::numbers::pi_v<float>;
        for (int s = 0; s <= sectors; ++s) {
            const float u = static_cast<float>(s) / static_cast<float>(sectors);
            const float theta = u * 2.0f * std::numbers::pi_v<float>;
            const float nx = std::sin(phi) * std::cos(theta);
            const float ny = std::cos(phi);
            const float nz = std::sin(phi) * std::sin(theta);
            Vertex vert{};
            vert.position[0] = nx * radius;
            vert.position[1] = ny * radius;
            vert.position[2] = nz * radius;
            vert.normal[0] = nx;
            vert.normal[1] = ny;
            vert.normal[2] = nz;
            vert.uv[0] = u;
            vert.uv[1] = v;
            vert.color[0] = 0.9f;
            vert.color[1] = 0.9f;
            vert.color[2] = 0.95f;
            vert.color[3] = 1.0f;
            m.vertices.push_back(vert);
        }
    }
    const int stride = sectors + 1;
    for (int r = 0; r < rings; ++r) {
        for (int s = 0; s < sectors; ++s) {
            const auto i0 = static_cast<std::uint32_t>(r * stride + s);
            const auto i1 = static_cast<std::uint32_t>(i0 + 1u);
            const auto i2 = static_cast<std::uint32_t>((r + 1) * stride + s);
            const auto i3 = static_cast<std::uint32_t>(i2 + 1u);
            m.indices.insert(m.indices.end(), {i0, i2, i1, i1, i2, i3});
        }
    }
    return m;
}

MeshData transformMeshToWorld(const MeshData& src, const Mat4& worldMat) {
    MeshData out = src;
    for (Vertex& v : out.vertices) {
        const Vec4 wp = worldMat * Vec4{v.position[0], v.position[1], v.position[2], 1.0f};
        const Vec4 wn = worldMat * Vec4{v.normal[0], v.normal[1], v.normal[2], 0.0f};
        const Vec3 nrm = normalize(Vec3{wn.x, wn.y, wn.z});
        v.position[0] = wp.x;
        v.position[1] = wp.y;
        v.position[2] = wp.z;
        v.normal[0] = nrm.x;
        v.normal[1] = nrm.y;
        v.normal[2] = nrm.z;
    }
    return out;
}

void applySakuraImNodesTheme(ImNodesStyle& st) noexcept {
    ImNodes::StyleColorsDark(&st);
    st.GridSpacing = 24.0f;
    st.NodeCornerRounding = 7.0f;
    st.NodePadding = ImVec2(11.0f, 7.0f);
    st.NodeBorderThickness = 1.4f;
    st.LinkThickness = 3.0f;
    st.LinkLineSegmentsPerLength = 0.16f;
    st.LinkHoverDistance = 10.0f;
    st.PinCircleRadius = 5.0f;
    st.PinQuadSideLength = 8.0f;
    st.PinTriangleSideLength = 9.5f;
    st.PinLineThickness = 1.6f;
    st.PinHoverRadius = 10.0f;
    st.MiniMapPadding = ImVec2(8.0f, 8.0f);
    st.MiniMapOffset = ImVec2(6.0f, 6.0f);

    st.Colors[ImNodesCol_NodeBackground]         = IM_COL32(25, 28, 36, 248);
    st.Colors[ImNodesCol_NodeBackgroundHovered]  = IM_COL32(32, 36, 46, 252);
    st.Colors[ImNodesCol_NodeBackgroundSelected] = IM_COL32(38, 43, 56, 255);
    st.Colors[ImNodesCol_NodeOutline]            = IM_COL32(66, 74, 96, 210);
    st.Colors[ImNodesCol_TitleBar]               = IM_COL32(46, 56, 82, 255);
    st.Colors[ImNodesCol_TitleBarHovered]        = IM_COL32(58, 72, 104, 255);
    st.Colors[ImNodesCol_TitleBarSelected]       = IM_COL32(238, 128, 34, 255); // Unity Orange highlight!
    st.Colors[ImNodesCol_Link]                   = IM_COL32(106, 208, 248, 235);
    st.Colors[ImNodesCol_LinkHovered]            = IM_COL32(255, 176, 114, 255);
    st.Colors[ImNodesCol_LinkSelected]           = IM_COL32(255, 140, 26, 255);
    st.Colors[ImNodesCol_Pin]                    = IM_COL32(112, 226, 248, 255);
    st.Colors[ImNodesCol_PinHovered]             = IM_COL32(255, 224, 128, 255);
    st.Colors[ImNodesCol_BoxSelector]            = IM_COL32(255, 140, 26, 42);
    st.Colors[ImNodesCol_BoxSelectorOutline]     = IM_COL32(255, 140, 26, 210);
    st.Colors[ImNodesCol_GridBackground]         = IM_COL32(16, 18, 24, 255);
    st.Colors[ImNodesCol_GridLine]               = IM_COL32(34, 38, 50, 140);
    st.Colors[ImNodesCol_GridLinePrimary]        = IM_COL32(54, 62, 82, 185);
    st.Colors[ImNodesCol_MiniMapBackground]      = IM_COL32(18, 20, 28, 220);
    st.Colors[ImNodesCol_MiniMapOutline]         = IM_COL32(78, 88, 114, 180);
    st.Colors[ImNodesCol_MiniMapNodeBackground]  = IM_COL32(238, 128, 42, 215);
    st.Colors[ImNodesCol_MiniMapLink]            = IM_COL32(118, 224, 250, 200);
}

void shaderNodeHeaderTheme(ShaderNodeType t, ImU32& hdr, ImU32& hdrHov, const char*& icon) noexcept {
    switch (ShaderGraph::categoryOf(t)) {
    case ShaderNodeCategory::InputGeometry:
    case ShaderNodeCategory::InputBasicScene:
        hdr    = IM_COL32(30, 92, 142, 255);
        hdrHov = IM_COL32(42, 118, 178, 255);
        icon   = ICON_PH_COMPASS " ";
        return;
    case ShaderNodeCategory::TextureAndUV:
        hdr    = IM_COL32(118, 52, 148, 255);
        hdrHov = IM_COL32(146, 68, 182, 255);
        icon   = ICON_PH_IMAGE " ";
        return;
    case ShaderNodeCategory::Artistic:
    case ShaderNodeCategory::AnimeStylized:
        hdr    = IM_COL32(168, 44, 96, 255);
        hdrHov = IM_COL32(204, 58, 118, 255);
        icon   = ICON_PH_SPARKLE " ";
        return;
    case ShaderNodeCategory::Procedural:
        hdr    = IM_COL32(28, 118, 108, 255);
        hdrHov = IM_COL32(38, 148, 136, 255);
        icon   = ICON_PH_CUBE " ";
        return;
    case ShaderNodeCategory::MasterStack:
        hdr    = IM_COL32(184, 104, 24, 255);
        hdrHov = IM_COL32(218, 128, 34, 255);
        icon   = ICON_PH_STAR_FOUR " ";
        return;
    default:
        hdr    = IM_COL32(44, 98, 76, 255);
        hdrHov = IM_COL32(58, 126, 98, 255);
        icon   = ICON_PH_FLOW_ARROW " ";
        return;
    }
}

void dialogueNodeHeaderTheme(DialogueNodeType t, ImU32& hdr, ImU32& hdrHov, const char*& icon) noexcept {
    switch (t) {
    case DialogueNodeType::Start:
        hdr    = IM_COL32(26, 128, 92, 255);
        hdrHov = IM_COL32(36, 162, 118, 255);
        icon   = ICON_PH_PLAY " ";
        return;
    case DialogueNodeType::Speech:
        hdr    = IM_COL32(168, 48, 98, 255);
        hdrHov = IM_COL32(202, 62, 122, 255);
        icon   = ICON_PH_CHAT_CIRCLE_DOTS " ";
        return;
    case DialogueNodeType::Choice:
        hdr    = IM_COL32(176, 108, 24, 255);
        hdrHov = IM_COL32(212, 134, 34, 255);
        icon   = ICON_PH_GIT_BRANCH " ";
        return;
    case DialogueNodeType::Condition:
        hdr    = IM_COL32(28, 104, 162, 255);
        hdrHov = IM_COL32(38, 132, 198, 255);
        icon   = ICON_PH_QUESTION " ";
        return;
    case DialogueNodeType::Action:
        hdr    = IM_COL32(96, 52, 162, 255);
        hdrHov = IM_COL32(122, 68, 198, 255);
        icon   = ICON_PH_FILE_CODE " ";
        return;
    default:
        hdr    = IM_COL32(132, 38, 58, 255);
        hdrHov = IM_COL32(168, 50, 76, 255);
        icon   = ICON_PH_POWER " ";
        return;
    }
}

ImU32 pinTypeColor(ShaderPinType t) noexcept {
    switch (t) {
    case ShaderPinType::Float:     return IM_COL32(115, 228, 172, 255);
    case ShaderPinType::Vec2:      return IM_COL32(112, 198, 252, 255);
    case ShaderPinType::Vec3:      return IM_COL32(252, 208, 108, 255);
    case ShaderPinType::Vec4:      return IM_COL32(246, 122, 186, 255);
    case ShaderPinType::Boolean:   return IM_COL32(186, 142, 252, 255);
    case ShaderPinType::Texture2D: return IM_COL32(255, 132, 98, 255);
    }
    return IM_COL32(210, 210, 220, 255);
}

const char* plainAssetTypeLabel(AssetKind k) noexcept {
    switch (k) {
    case AssetKind::Mesh:           return "3D Mesh";
    case AssetKind::Material:       return "Material";
    case AssetKind::Animation:      return "Animation";
    case AssetKind::ShaderGraph:    return "Shader Graph";
    case AssetKind::LuaScript:      return "Lua Script";
    case AssetKind::AudioWav:       return "Audio Clip";
    case AssetKind::VrmCharacter:   return "Character Rig";
    case AssetKind::PackageArchive: return "Bundle Archive";
    }
    return "Asset";
}

const char* phosphorIconForAssetKind(AssetKind k, ImU32& outTint) noexcept {
    switch (k) {
    case AssetKind::LuaScript:
        outTint = IM_COL32(98, 206, 255, 255);
        return ICON_PH_FILE_CODE;
    case AssetKind::AudioWav:
        outTint = IM_COL32(106, 236, 172, 255);
        return ICON_PH_SPEAKER_HIGH;
    case AssetKind::Animation:
        outTint = IM_COL32(255, 196, 92, 255);
        return ICON_PH_FILM_STRIP;
    case AssetKind::VrmCharacter:
        outTint = IM_COL32(250, 126, 184, 255);
        return ICON_PH_USER_CIRCLE;
    case AssetKind::Mesh:
        outTint = IM_COL32(168, 182, 255, 255);
        return ICON_PH_CUBE;
    case AssetKind::Material:
        outTint = IM_COL32(226, 138, 255, 255);
        return ICON_PH_SPARKLE;
    case AssetKind::ShaderGraph:
        outTint = IM_COL32(108, 234, 224, 255);
        return ICON_PH_SHARE_NETWORK;
    case AssetKind::PackageArchive:
        outTint = IM_COL32(255, 152, 92, 255);
        return ICON_PH_PACKAGE;
    }
    outTint = IM_COL32(210, 216, 230, 255);
    return ICON_PH_FILE_CODE;
}

std::shared_ptr<Walnut::Image> makeImageFromImageData(const ImageData& src, std::uint32_t thumbSize = 96u) {
    std::vector<std::uint8_t> px(static_cast<std::size_t>(thumbSize) * thumbSize * 4u, 0u);
    for (std::uint32_t y = 0; y < thumbSize; ++y) {
        for (std::uint32_t x = 0; x < thumbSize; ++x) {
            const std::size_t di = (static_cast<std::size_t>(y) * thumbSize + x) * 4u;
            const bool checker = (((x / 8u) + (y / 8u)) & 1u) != 0u;
            const float bg = checker ? 34.0f : 22.0f;
            if (src.width > 0u && src.height > 0u && !src.pixels.empty()) {
                const std::uint32_t sx = std::min(src.width - 1u, (x * src.width) / thumbSize);
                const std::uint32_t sy = std::min(src.height - 1u, (y * src.height) / thumbSize);
                const std::size_t si = (static_cast<std::size_t>(sy) * src.width + sx) * 4u;
                const float a = static_cast<float>(src.pixels[si + 3u]) / 255.0f;
                px[di + 0u] = static_cast<std::uint8_t>(lerp(bg, static_cast<float>(src.pixels[si + 0u]), a));
                px[di + 1u] = static_cast<std::uint8_t>(lerp(bg, static_cast<float>(src.pixels[si + 1u]), a));
                px[di + 2u] = static_cast<std::uint8_t>(lerp(bg + 6.0f, static_cast<float>(src.pixels[si + 2u]), a));
                px[di + 3u] = 255u;
            } else {
                px[di + 0u] = 32u;
                px[di + 1u] = 36u;
                px[di + 2u] = 48u;
                px[di + 3u] = 255u;
            }
        }
    }
    return std::make_shared<Walnut::Image>(thumbSize, thumbSize, Walnut::ImageFormat::RGBA, px.data());
}

} // namespace

SakuraEditorLayer::SakuraEditorLayer(EditorWorkspaceLayout initialLayout)
    : layoutMode_(initialLayout) {}

// ============================================================================
// Godot 4.6 Modern + passivestar/godot-minimal-theme + Unity Clean Styling
// ============================================================================
void SakuraEditorLayer::ApplyMinimalStudioTheme(int themeIndex) {
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowPadding     = ImVec2(10.0f, 9.0f);
    st.FramePadding      = ImVec2(8.0f, 5.0f);
    st.CellPadding       = ImVec2(6.0f, 5.0f);
    st.ItemSpacing       = ImVec2(7.0f, 6.0f);
    st.ItemInnerSpacing  = ImVec2(6.0f, 4.0f);
    st.IndentSpacing     = 16.0f;
    st.ScrollbarSize     = 11.0f;
    st.GrabMinSize       = 10.0f;

    st.WindowBorderSize  = 1.0f;
    st.ChildBorderSize   = 1.0f;
    st.PopupBorderSize   = 1.0f;
    st.FrameBorderSize   = 1.0f;
    st.TabBorderSize     = 0.0f;

    st.WindowRounding    = 7.0f;
    st.ChildRounding     = 6.0f;
    st.FrameRounding     = 5.5f;
    st.PopupRounding     = 7.0f;
    st.ScrollbarRounding = 8.0f;
    st.GrabRounding      = 5.0f;
    st.TabRounding       = 5.5f;

    ImVec4* c = st.Colors;
    if (themeIndex == 2) {
        // Clean Daylight Studio Theme
        ImGui::StyleColorsLight(&st);
        c[ImGuiCol_WindowBg]       = ImVec4(0.95f, 0.96f, 0.98f, 1.0f);
        c[ImGuiCol_ChildBg]        = ImVec4(0.98f, 0.98f, 1.00f, 1.0f);
        c[ImGuiCol_FrameBg]        = ImVec4(0.89f, 0.91f, 0.95f, 1.0f);
        c[ImGuiCol_Header]         = ImVec4(0.84f, 0.88f, 0.96f, 1.0f);
        c[ImGuiCol_Button]         = ImVec4(0.86f, 0.89f, 0.95f, 1.0f);
        return;
    }

    if (themeIndex == 3) {
        // "Vermilion Slab" studio chrome: the same palette as the game UI, so the editor no
        // longer speaks a different colour language than the product it edits.
        const VermilionSlabPalette p = vermilionSlabPalette();
        st.WindowRounding = 0.0f;
        st.ChildRounding = 0.0f;
        st.FrameRounding = 0.0f;
        st.PopupRounding = 0.0f;
        st.ScrollbarRounding = 0.0f;
        st.GrabRounding = 0.0f;
        st.TabRounding = 0.0f;
        const auto col = [](const UiColor& c) { return ImVec4(c.r, c.g, c.b, c.a); };
        c[ImGuiCol_Text]                  = col(p.cream);
        c[ImGuiCol_TextDisabled]          = col(p.muted);
        c[ImGuiCol_WindowBg]              = col(p.ink);
        c[ImGuiCol_ChildBg]               = col(p.panel);
        c[ImGuiCol_PopupBg]               = col(p.panel);
        c[ImGuiCol_Border]                = col(p.panelHigh);
        c[ImGuiCol_BorderShadow]          = ImVec4(0.0f, 0.0f, 0.0f, 0.55f);
        c[ImGuiCol_FrameBg]               = col(p.panelHigh);
        c[ImGuiCol_FrameBgHovered]        = ImVec4(p.crimson.r * 0.45f, p.crimson.g * 0.45f, p.crimson.b * 0.45f, 1.0f);
        c[ImGuiCol_FrameBgActive]         = ImVec4(p.crimson.r * 0.65f, p.crimson.g * 0.65f, p.crimson.b * 0.65f, 1.0f);
        c[ImGuiCol_TitleBg]               = col(p.ink);
        c[ImGuiCol_TitleBgActive]         = col(p.panel);
        c[ImGuiCol_MenuBarBg]             = col(p.ink);
        c[ImGuiCol_CheckMark]             = col(p.crimson);
        c[ImGuiCol_SliderGrab]            = col(p.crimson);
        c[ImGuiCol_SliderGrabActive]      = col(p.gold);
        c[ImGuiCol_Button]                = col(p.panelHigh);
        c[ImGuiCol_ButtonHovered]         = col(p.crimson);
        c[ImGuiCol_ButtonActive]          = col(p.gold);
        c[ImGuiCol_Header]                = col(p.panelHigh);
        c[ImGuiCol_HeaderHovered]         = ImVec4(p.crimson.r * 0.8f, p.crimson.g * 0.8f, p.crimson.b * 0.8f, 1.0f);
        c[ImGuiCol_HeaderActive]          = col(p.crimson);
        c[ImGuiCol_Separator]             = col(p.panelHigh);
        c[ImGuiCol_Tab]                   = col(p.panel);
        c[ImGuiCol_TabHovered]            = col(p.crimson);
        c[ImGuiCol_TabSelected]           = col(p.panelHigh);
        c[ImGuiCol_ScrollbarBg]           = col(p.ink);
        c[ImGuiCol_ScrollbarGrab]         = col(p.panelHigh);
        c[ImGuiCol_ScrollbarGrabHovered]  = col(p.crimson);
        c[ImGuiCol_TextSelectedBg]        = ImVec4(p.crimson.r, p.crimson.g, p.crimson.b, 0.35f);
        c[ImGuiCol_NavCursor]             = col(p.gold);
        return;
    }

    // Default (0): Passivestar Godot-Minimal Slate x Sakura Warm Accent
    // Option  (1): Unity Pro Charcoal
    const bool unityCharcoal = (themeIndex == 1);
    c[ImGuiCol_Text]                  = ImVec4(0.92f, 0.93f, 0.96f, 1.00f);
    c[ImGuiCol_TextDisabled]          = ImVec4(0.54f, 0.57f, 0.65f, 1.00f);
    c[ImGuiCol_WindowBg]              = unityCharcoal ? ImVec4(0.14f, 0.14f, 0.15f, 1.0f) : ImVec4(0.105f, 0.115f, 0.145f, 1.00f);
    c[ImGuiCol_ChildBg]               = unityCharcoal ? ImVec4(0.12f, 0.12f, 0.13f, 1.0f) : ImVec4(0.090f, 0.098f, 0.125f, 1.00f);
    c[ImGuiCol_PopupBg]               = ImVec4(0.13f, 0.14f, 0.18f, 0.98f);
    c[ImGuiCol_Border]                = ImVec4(0.20f, 0.22f, 0.28f, 0.85f);
    c[ImGuiCol_BorderShadow]          = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_FrameBg]               = ImVec4(0.15f, 0.165f, 0.21f, 1.00f);
    c[ImGuiCol_FrameBgHovered]        = ImVec4(0.20f, 0.22f, 0.28f, 1.00f);
    c[ImGuiCol_FrameBgActive]         = ImVec4(0.24f, 0.26f, 0.34f, 1.00f);
    c[ImGuiCol_TitleBg]               = ImVec4(0.085f, 0.095f, 0.12f, 1.00f);
    c[ImGuiCol_TitleBgActive]         = ImVec4(0.11f, 0.125f, 0.16f, 1.00f);
    c[ImGuiCol_MenuBarBg]             = ImVec4(0.085f, 0.095f, 0.12f, 1.00f);
    c[ImGuiCol_CheckMark]             = ImVec4(1.00f, 0.56f, 0.14f, 1.00f); // Crisp Unity Orange checkmarks!
    c[ImGuiCol_SliderGrab]            = ImVec4(0.94f, 0.48f, 0.68f, 1.00f);
    c[ImGuiCol_SliderGrabActive]      = ImVec4(1.00f, 0.60f, 0.18f, 1.00f);
    c[ImGuiCol_Button]                = ImVec4(0.17f, 0.19f, 0.245f, 1.00f);
    c[ImGuiCol_ButtonHovered]         = ImVec4(0.24f, 0.27f, 0.35f, 1.00f);
    c[ImGuiCol_ButtonActive]          = ImVec4(0.92f, 0.48f, 0.14f, 1.00f);
    c[ImGuiCol_Header]                = ImVec4(0.18f, 0.20f, 0.265f, 1.00f);
    c[ImGuiCol_HeaderHovered]         = ImVec4(0.24f, 0.27f, 0.35f, 1.00f);
    c[ImGuiCol_HeaderActive]          = ImVec4(0.95f, 0.52f, 0.14f, 0.48f);
    c[ImGuiCol_Separator]             = ImVec4(0.20f, 0.22f, 0.28f, 1.00f);
    c[ImGuiCol_Tab]                   = ImVec4(0.11f, 0.12f, 0.155f, 1.00f);
    c[ImGuiCol_TabHovered]            = ImVec4(0.22f, 0.25f, 0.33f, 1.00f);
    c[ImGuiCol_TabSelected]           = ImVec4(0.175f, 0.195f, 0.255f, 1.00f);
    c[ImGuiCol_TabDimmed]             = ImVec4(0.09f, 0.10f, 0.13f, 1.00f);
    c[ImGuiCol_TabDimmedSelected]     = ImVec4(0.14f, 0.155f, 0.20f, 1.00f);
}

void SakuraEditorLayer::OnAttach() {
    editorPrefs_.loadYaml("assets/editor_preferences.yaml");
    ApplyMinimalStudioTheme(editorPrefs_.uiThemeIndex);

    // 0. Install Crash Detection & Watchdog System
    crashReporter_.installProcessHandlers("build/crash_reports");

    // 1. Initialize Sculpted Anime Rig & Clutter-Free Render Settings
    rig_ = anime::WickedAnimeRig::createShowcase();
    rig_.config.drawDebugGizmos = false; // Clutter-free viewport by default; toggleable in pill bar!
    rig_.config.forceTalking = false;
    rig_.config.emotionWeight = 0.76f;

    viewportSettings_.width = 880u;
    viewportSettings_.height = 495u;
    viewportSettings_.supersample2x = false;
    viewportSettings_.camera.position = {0.26f, 1.38f, 2.75f};
    viewportSettings_.camera.target = {0.06f, 1.12f, 0.0f};
    viewportSettings_.camera.verticalFovDeg = 41.0f;
    viewportSettings_.advancedAnime.sdfFaceShadowEnabled = true;
    viewportSettings_.advancedAnime.stencilSeeThroughEyes = true;
    viewportSettings_.advancedAnime.bangOverEyeOpacity = 0.42f;
    viewportSettings_.advancedAnime.screenSpaceHairShadow = true;
    viewportSettings_.advancedAnime.kajiyaDualHairSheen = true;
    viewportSettings_.advancedAnime.matcapAngelRingIntensity = 0.44f;
    viewportSettings_.advancedAnime.kuwaharaBackground = true;

    // 2. Initialize VFX Systems + Generate & Save Real 4x4 RGBA8 Sprite-Sheet Flipbook Atlases!
    vfxSprites_.generateAllAtlases(256u);
    vfxSprites_.exportAllPngsToDisk("assets/textures/vfx");

    flipbookEmitters_.push_back(FlipbookVfxEmitter::createPreset(
        AaaVfxPreset::CampfireFlameAndSmoke, {-1.05f, 0.06f, 0.22f}));
    flipbookEmitters_.push_back(FlipbookVfxEmitter::createPreset(
        AaaVfxPreset::SciFiPlasmaCoreAnomaly, {1.12f, 0.15f, -0.35f}));
    for (int step = 0; step < 18; ++step) {
        for (auto& fe : flipbookEmitters_) fe.update(1.0f / 30.0f, static_cast<float>(step) * 0.033f);
    }

    sunFlare_.settings.enabled = true;
    sunFlare_.settings.sunDirection = normalize(Vec3{-0.46f, 0.54f, -0.70f});
    sunFlare_.settings.intensity = 0.85f;

    emitters_.push_back(EmittedParticleSystem::makeSakuraPetalPreset());
    emitters_.push_back(EmittedParticleSystem::makeSpiritSlashSparkPreset());
    emitters_.push_back(EmittedParticleSystem::makeCelestialAuraPreset());
    emitters_[0].burst(36, emitters_[0].emitterPosition);
    emitters_[1].burst(24, emitters_[1].emitterPosition);

    meadowHair_.regenerateRing(2026u);
    forceFields_.push_back(ForceFieldComponent{});

    // 2b. Initialize Humanoid Retargeting Profiles, GTA-VI Living World NPCs & Scene Presets
    retargetProfiles_ = {
        HumanoidRigProfile::makeVictoriaStandard(),
        HumanoidRigProfile::makeTallSamuraiBoss(),
        HumanoidRigProfile::makeCompactChibiSpirit(),
        HumanoidRigProfile::makeMixamoExternalRig(),
    };
    gtaNpcs_.populateDefaultShrineTownPlaza();
    scenePresets_.scanOrInitScenes("assets/scenes");

    // 3. Build Clean, Human-Readable Hierarchical ECS Scene Graph
    cachedShaderSphereMesh_ = buildSmoothUvSphereMesh(0.34f, 20, 28);

    rootStageEntity_      = ecs_.createEntity("SakuraShrineScene");
    heroineEntity_        = ecs_.createEntity("Victoria Rubin (Player)", rootStageEntity_);
    headEntity_           = ecs_.createEntity("Head & Face Shadow", heroineEntity_);
    springHairEntity_     = ecs_.createEntity("Hair & Skirt Physics", heroineEntity_);
    katanaEntity_         = ecs_.createEntity("Spirit Katana", heroineEntity_);
    shaderOrbEntity_      = ecs_.createEntity("Shader Preview Sphere", rootStageEntity_);
    campfireVfxEntity_    = ecs_.createEntity("Campfire Fire & Smoke VFX", rootStageEntity_);
    plasmaVfxEntity_      = ecs_.createEntity("Sci-Fi Plasma Core VFX", rootStageEntity_);
    petalEmitterEntity_   = ecs_.createEntity("Sakura Blossom Emitters", rootStageEntity_);
    sparkEmitterEntity_   = ecs_.createEntity("Slash Sparks", katanaEntity_);
    meadowEntity_         = ecs_.createEntity("Blossom Grass Ring", rootStageEntity_);
    forceFieldEntity_     = ecs_.createEntity("Wind Vortex Field", rootStageEntity_);
    voiceAudioEntity_     = ecs_.createEntity("Character Voice 3D", headEntity_);
    directorScriptEntity_ = ecs_.createEntity("ShrineDirector.lua", rootStageEntity_);
    weatherSunEntity_     = ecs_.createEntity("Sun Light & Lens Flare", rootStageEntity_);

    if (auto* tr = ecs_.transforms.get(heroineEntity_))      tr->translationLocal = {0.0f, 0.0f, 0.0f};
    if (auto* tr = ecs_.transforms.get(headEntity_))         tr->translationLocal = {0.0f, 1.93f, 0.02f};
    if (auto* tr = ecs_.transforms.get(katanaEntity_))       tr->translationLocal = {0.26f, 1.18f, 0.24f};
    if (auto* tr = ecs_.transforms.get(shaderOrbEntity_))    tr->translationLocal = {0.92f, 1.18f, 0.32f};
    if (auto* tr = ecs_.transforms.get(campfireVfxEntity_))  tr->translationLocal = {-1.05f, 0.06f, 0.22f};
    if (auto* tr = ecs_.transforms.get(plasmaVfxEntity_))    tr->translationLocal = {1.12f, 0.15f, -0.35f};

    animClipEntity_ = ecs_.buildDefaultAnimeClipLibrary(heroineEntity_, katanaEntity_, sparkEmitterEntity_, voiceAudioEntity_);
    ecs_.updateHierarchy();
    selectedEntity_ = heroineEntity_;

    // 4. Initialize Audio Engine + Synthesized WAV Assets + Lip-Sync Voice Playback
    const int voiceSnd = audio_.registerSound(AudioEngine::synthesizeAnimeVoiceLine());
    const int slashSnd = audio_.registerSound(AudioEngine::synthesizeKatanaSlashSfx());
    const int kotoSnd  = audio_.registerSound(AudioEngine::synthesizeShrineKotoLoop());
    voiceInstId_    = audio_.createInstance(voiceSnd, AudioSubmixType::Voice, true, true);
    slashSfxInstId_ = audio_.createInstance(slashSnd, AudioSubmixType::SoundEffect, false, true);
    bgmInstId_      = audio_.createInstance(kotoSnd, AudioSubmixType::Music, true, false);
    audio_.play(voiceInstId_);
    audio_.play(bgmInstId_);
    audio_.startHardwareDevice(44100u, true);

    // 4b. Initialize Terrain, Jolt Physics, NavMesh, BVH & RmlUi
    terrainWorld_.updateStreaming(viewportSettings_.camera.position, jobSystem_);
    cachedTerrainMesh_ = terrainWorld_.buildCombinedResidentMesh();
    cachedToriiMesh_ = buildVermilionToriiMesh();

    joltPhysics_.buildDefaultShrinePhysicsArena(&cachedTerrainMesh_);
    joltPhysics_.stepSimulation(1.0f / 60.0f, 1);

    navMesh_.buildFromMesh(cachedTerrainMesh_, {
        {{-2.15f, 0.0f, -2.95f}, 0.45f},
        {{ 2.15f, 0.0f, -2.95f}, 0.45f},
        {{-0.90f, 0.0f,  0.42f}, 0.35f},
        {{ 0.96f, 0.0f,  0.36f}, 0.35f}});
    aiCrowd_.addAgent({-1.85f, 0.0f, -1.95f}, {1.65f, 0.0f, 1.35f}, 2.4f, AIAgentBehavior::PatrolShrine);
    activeNavPath_ = navMesh_.findSmoothPath({-1.85f, 0.0f, -1.95f}, {0.95f, 0.0f, 1.15f});

    viewportSettings_.enableHybridRayTracing = true;
    rmlHud_.initialize(static_cast<int>(viewportSettings_.width), static_cast<int>(viewportSettings_.height));

    vk13Rhi_.probeSystemCapabilities();
    psoCache_.prewarmPermutations(vk13::PipelineStateCache::defaultSakuraEnginePermutations(), jobSystem_);
    psoCache_.saveToFile("build/cache/sakura_vk13_pso.cache");

    totalBuiltMeshlets_ = 0u;
    for (const MeshData& sm : rig_.scene.meshes) {
        totalBuiltMeshlets_ += static_cast<std::uint32_t>(MeshletClusterizer::buildMeshlets(sm).meshlets.size());
    }
    totalBuiltMeshlets_ += static_cast<std::uint32_t>(MeshletClusterizer::buildMeshlets(cachedToriiMesh_).meshlets.size());
    virtualTextures_.updateStreaming(16u, jobSystem_);

    // 5. Initialize All 8 Unity URP Sci-Fi & Non-Sci-Fi ShaderGraph Presets + Material Registry!
    shaderGraphs_.clear();
    shaderGraphs_.push_back(ShaderGraph::makeAnimeSkinSdfPreset());
    shaderGraphs_.push_back(ShaderGraph::makeCelestialHairAngelRingPreset());
    shaderGraphs_.push_back(ShaderGraph::makeSpiritBladeAuraPreset());
    shaderGraphs_.push_back(ShaderGraph::makeSciFiCyberHologramPreset());
    shaderGraphs_.push_back(ShaderGraph::makeSciFiPlasmaForcefieldPreset());
    shaderGraphs_.push_back(ShaderGraph::makeSciFiPhaseDissolvePreset());
    shaderGraphs_.push_back(ShaderGraph::makeNatureFireEmberFlipbookPreset());
    shaderGraphs_.push_back(ShaderGraph::makeStylizedWaterCausticsPreset());

    materialRegistry_.registerDefaults(shaderGraphs_);
    // Bind Sci-Fi Cyber Hologram Material directly onto the 3D `Shader Preview Sphere` GameObject!
    materialRegistry_.assignMaterialToEntity(shaderOrbEntity_, "Mat_SciFiCyberHologram");
    materialRegistry_.saveMaterialsYaml("assets/materials/project_materials.sakumat.yaml");

    cachedGlslSource_ = shaderGraphs_[0].compileToGLSL();
    YamlAssetSerializer::saveShaderGraphFile("assets/shaders/scifi_cyber_hologram.sgraph.yaml", shaderGraphs_[3]);

    shaderImNodesCtx_ = ImNodes::CreateContext();
    ImNodes::SetCurrentContext(shaderImNodesCtx_);
    applySakuraImNodesTheme(ImNodes::GetStyle());

    dialogueImNodesCtx_ = ImNodes::CreateContext();
    ImNodes::SetCurrentContext(dialogueImNodesCtx_);
    applySakuraImNodesTheme(ImNodes::GetStyle());

    dialogueGraph_ = DialogueGraphSystem::createShrineChroniclesPreset();
    dialogueGraph_.saveToFile("assets/dialogue/shrine_chronicles.yaml");

    arcSysTimeline_ = anime::ArcSysTimelineClip::createCrimsonFinisherPreset();
    arcSysTimeline_.saveToFile("assets/timelines/arcsys_crimson_finisher.yaml");

    if (rig_.vrmCharacter != nullptr && rig_.vrmCharacter->loaded) {
        anime::TopologySdfBakeStats bakeStats{};
        rig_.vrmCharacter->sdfFaceMap = anime::TopologyFaceSdfBaker::bakeFromVrmTopology(
            *rig_.vrmCharacter, 256u, 32u, &bakeStats);
    }

    rmlSuite_.initialize(static_cast<int>(viewportSettings_.width), static_cast<int>(viewportSettings_.height));
    network_.startLocalHostAndClient(0u);

    // 7. Wire Lua 5.4 Scripting Engine + Save Real Script Asset on Disk for External IDE Opening!
    LuaEngineBindings lb{};
    lb.ecs = &ecs_;
    lb.animeRig = &rig_;
    lb.audio = &audio_;
    lb.weather = &weather_;
    lb.emitters = &emitters_;
    lb.rmlSuite = &rmlSuite_;
    lb.dialogue = &dialogueGraph_;
    lb.onNetworkSend = [this](const std::string& msg) { network_.sendRpcEvent(msg); };
    lua_.setBindings(lb);
    rmlSuite_.attachSystems(&lua_, &dialogueGraph_, &rig_);

    ScriptComponent startupScript;
    startupScript.name = "ShrineDirector.lua";
    startupScript.flags = ScriptComponent::PLAYING | ScriptComponent::PLAY_ONCE;
    startupScript.sourceCode = LuaScriptEngine::makeDefaultSakuraStartupScript();
    scripts_.push_back(startupScript);
    std::filesystem::create_directories("assets/scripts");
    {
        std::ofstream sf("assets/scripts/ShrineDirector.lua");
        if (sf) sf << startupScript.sourceCode;
    }
    lua_.updateScriptComponents(scripts_, 1.0f / 60.0f);

    if (layoutMode_ == EditorWorkspaceLayout::DialogueAndUiSuite) {
        useRmlGameSuiteOverlay_ = true;
        showRmlHudOverlay_ = true;
        enableThreeHeroineParty_ = true;
        partyDirector_.initializeThreeHeroineParty(rig_);
        for (const auto& dn : dialogueGraph_.nodes()) {
            if (dn.type == DialogueNodeType::Choice) {
                dialogueGraph_.jumpToNode(dn.id, &lua_);
                break;
            }
        }
        rmlSuite_.setScreen(GameUiScreen::DialogueVN);
    }

    // 8. Register Project Assets & Build Initial .sakupak Archive
    projectSettings_.version = "0.8.0";
    packager_.addTextAsset("SakuraToonSkin_SDF.sgraph", "shaders/SakuraToonSkin_SDF.glsl",
                           AssetKind::ShaderGraph, shaderGraphs_[0].compileToGLSL());
    packager_.addTextAsset("SciFi_CyberHologram.sgraph", "shaders/SciFi_CyberHologram.glsl",
                           AssetKind::ShaderGraph, shaderGraphs_[3].compileToGLSL());
    packager_.addTextAsset("ShrineDirector.lua", "assets/scripts/ShrineDirector.lua",
                           AssetKind::LuaScript, startupScript.sourceCode);
    packager_.addTextAsset("Victoria_Rubin.vrm", "assets/models/Victoria_Rubin.vrm",
                           AssetKind::VrmCharacter, "{\"asset\":{\"version\":\"2.0\"}}");
    packager_.addTextAsset("KatanaSpiritSlash.anim", "animations/KatanaSpiritSlash.anim",
                           AssetKind::Animation, "SAKURA_ANIM_CLIP_V1:KatanaSpiritSlash:2.4s");
    packager_.addTextAsset("Voice_SakuraHeroine.wav", "audio/Voice_SakuraHeroine.wav",
                           AssetKind::AudioWav, "RIFF_WAVE_PCM16_22050HZ");

    std::filesystem::create_directories("build/packages");
    BuildStandalonePackage("build/packages/SakuraShrineChronicles.sakupak");

    // 9. Create Walnut Images & Populate Asset Browser Previews
    viewportImage_ = std::make_shared<Walnut::Image>(viewportSettings_.width, viewportSettings_.height, Walnut::ImageFormat::RGBA);
    shaderPreviewImage_ = std::make_shared<Walnut::Image>(128u, 128u, Walnut::ImageFormat::RGBA);
    game1ViewportImage_ = std::make_shared<Walnut::Image>(960u, 540u, Walnut::ImageFormat::RGBA);
    RebuildStudioAssetCatalog();
    PopulateAssetThumbnails();
    RefreshShaderPreview();
    RefreshViewportRender();

    if (layoutMode_ == EditorWorkspaceLayout::PlayableGame1Arena) {
        RefreshGame1ViewportRender();
    }
}

void SakuraEditorLayer::OnDetach() {
    editorPrefs_.saveYaml("assets/editor_preferences.yaml");
    if (shaderImNodesCtx_ != nullptr) {
        ImNodes::DestroyContext(shaderImNodesCtx_);
        shaderImNodesCtx_ = nullptr;
    }
    if (dialogueImNodesCtx_ != nullptr) {
        ImNodes::DestroyContext(dialogueImNodesCtx_);
        dialogueImNodesCtx_ = nullptr;
    }
    audio_.stopHardwareDevice();
    network_.stop();
}

void SakuraEditorLayer::SelectEntity(Entity e) {
    selectedEntity_ = e;
    RefreshViewportRender();
}

void SakuraEditorLayer::FocusCameraOnEntity(Entity targetEntity) {
    Vec3 focusCenter{0.0f, 1.12f, 0.0f};
    float focusDistance = 2.45f;

    if (targetEntity == heroineEntity_ || targetEntity == katanaEntity_ || targetEntity == headEntity_) {
        focusCenter = rig_.rootWorldPosition + Vec3{0.0f, 1.15f, 0.0f};
        focusDistance = (targetEntity == headEntity_) ? 1.15f : 2.35f;
    } else if (targetEntity == shaderOrbEntity_) {
        if (const auto* tr = ecs_.transforms.get(shaderOrbEntity_)) {
            focusCenter = tr->translationLocal;
        }
        focusDistance = 1.45f;
    } else if (const auto* tr = ecs_.transforms.get(targetEntity)) {
        focusCenter = tr->translationLocal + Vec3{0.0f, 0.45f, 0.0f};
        focusDistance = 2.15f;
    }

    const Vec3 viewDir = normalize(viewportSettings_.camera.position - viewportSettings_.camera.target);
    viewportSettings_.camera.target = focusCenter;
    viewportSettings_.camera.position = focusCenter + viewDir * focusDistance;
    lua_.backlog().post(BackLogLevel::Info,
        "Focused camera [F] on entity #" + std::to_string(targetEntity), simTime_);
    RefreshViewportRender();
}

void SakuraEditorLayer::SetWorkspaceLayout(EditorWorkspaceLayout layout) {
    layoutMode_ = layout;
    dockInitialized_ = false;
    if (layout == EditorWorkspaceLayout::ShaderGraphAndSequencer) {
        activeGraphIdx_ = 3u; // Highlight SciFi_CyberHologramScanline by default in ShaderGraph workspace!
        positionedShaderGraphIdx_ = 999u;
        RefreshShaderPreview();
    } else if (layout == EditorWorkspaceLayout::DialogueAndUiSuite) {
        useRmlGameSuiteOverlay_ = true;
        showRmlHudOverlay_ = true;
        rmlSuite_.setScreen(GameUiScreen::DialogueVN);
        RefreshViewportRender();
    } else if (layout == EditorWorkspaceLayout::PlayableGame1Arena) {
        RefreshGame1ViewportRender();
    } else if (layout == EditorWorkspaceLayout::HairAndAdaptiveQuality) {
        RefreshHairLabRender();
    }
}

void SakuraEditorLayer::RefreshGame1ViewportRender() {
    if (!game1Initialized_) {
        game1Slice_.initialize(960, 540);
        game1Slice_.startNewArenaCampaign(true);
        game1Slice_.drawHitboxHurtboxGizmos = true;
        game1Slice_.drawEnemyNavPaths = true;
        // Enable Lock-On so the crisp cyan Lock-On Reticle renders over the target enemy!
        game1Slice_.input().setButtonRaw(InputButton::KeyTab, true);
        game1Slice_.stepFrame(1.0f / 60.0f);
        game1Slice_.input().setButtonRaw(InputButton::KeyTab, false);
        // KeyTab is shared by Lock-On and Pause, so that first edge parks the slice on the pause
        // overlay. Hop back into the live arena before the warmup, otherwise the whole input clip
        // (hits, combo and finisher feedback) plays hidden behind the pause screen.
        if (game1Slice_.currentPhase() != RenderPathPhase::ActiveArena3DPath) {
            game1Slice_.activatePath(RenderPathPhase::ActiveArena3DPath, false);
            game1Slice_.stepFrame(1.0f / 60.0f);
        }
        game1Slice_.fadeManager().startTransition(0.10f, FadeStyle::SmoothColorFade);
        game1Slice_.fadeManager().update(0.20f); // Snap the residual pause fade shut (alpha -> 0)
        for (int i = 0; i < 84; ++i) {
            game1Slice_.input().setButtonRaw(InputButton::KeyW, i < 42);
            game1Slice_.input().setButtonRaw(InputButton::KeyJ, (i == 36 || i == 54));
            game1Slice_.input().setButtonRaw(InputButton::KeyK, (i == 72));
            game1Slice_.stepFrame(1.0f / 60.0f);
        }
        game1Slice_.input().setButtonRaw(InputButton::KeyW, false);
        game1Slice_.input().setButtonRaw(InputButton::KeyJ, false);
        game1Slice_.input().setButtonRaw(InputButton::KeyK, false);
        // Safety net: the studio viewport must never capture the pause screen.
        if (game1Slice_.currentPhase() != RenderPathPhase::ActiveArena3DPath) {
            game1Slice_.activatePath(RenderPathPhase::ActiveArena3DPath, false);
        }
        game1Slice_.fadeManager().startTransition(0.10f, FadeStyle::SmoothColorFade);
        game1Slice_.fadeManager().update(0.20f);
        game1Initialized_ = true;
    }
    const renderer::ImageRGBA8 frame = game1Slice_.renderFrame(960u, 540u, false);
    if (game1ViewportImage_ != nullptr && frame.width > 0u && frame.height > 0u) {
        game1ViewportImage_->Resize(frame.width, frame.height);
        game1ViewportImage_->SetData(frame.pixels.data());
    }
}

bool SakuraEditorLayer::BuildStandalonePackage(const std::string& outputPakPath) {
    std::size_t written = 0u;
    if (packager_.buildPackage(projectSettings_, outputPakPath, &written)) {
        lastBuiltPakBytes_ = written;
        lastBuiltPakPath_ = outputPakPath;
        lua_.backlog().post(BackLogLevel::Packager,
            "Packed '" + outputPakPath + "' (" + std::to_string(written / 1024u) + " KB).", simTime_);
        return true;
    }
    return false;
}

void SakuraEditorLayer::RebuildStudioAssetCatalog() {
    studioAssets_.clear();
    int imgCounter = 0;

    // 1. Live VFX Flipbook Sprite Sheets (have real 2D image previews!)
    for (int k = 0; k < static_cast<int>(VfxSpriteKind::Count); ++k) {
        const auto kind = static_cast<VfxSpriteKind>(k);
        StudioAssetItem it{};
        it.uid = "uid://vfx_atlas_" + std::to_string(k + 1);
        it.displayName = std::filesystem::path(vfxSpriteDefaultPath(kind)).filename().string();
        it.virtualPath = vfxSpriteDefaultPath(kind);
        it.diskPath = vfxSpriteDefaultPath(kind);
        it.kind = AssetKind::Material;
        it.hasImagePreview = true;
        it.previewImageIdx = imgCounter++;
        it.sizeBytes = 256u * 256u * 4u;
        it.metadataSummary = std::string(vfxSpriteKindName(kind)) + " | 256x256 RGBA8 (16 frames)";
        studioAssets_.push_back(std::move(it));
    }

    // 2. Materials & ShaderGraphs (rendered 3D sphere image previews!)
    for (std::size_t i = 0; i < materialRegistry_.materials().size() && i < 4u; ++i) {
        const auto& mat = materialRegistry_.materials()[i];
        StudioAssetItem it{};
        it.uid = mat.uid;
        it.displayName = mat.name + ".mat";
        it.virtualPath = "assets/materials/" + mat.name + ".sakumat.yaml";
        it.diskPath = "assets/materials/project_materials.sakumat.yaml";
        it.kind = AssetKind::Material;
        it.hasImagePreview = true;
        it.previewImageIdx = imgCounter++;
        it.sizeBytes = 1420u;
        it.metadataSummary = "URP Material -> Shader: " + mat.shaderGraphName;
        studioAssets_.push_back(std::move(it));
    }

    // 3. Non-Image Assets -> Crisp Phosphor Vector Icons in Asset Browser!
    studioAssets_.push_back({"uid://scr_shrine_director", "ShrineDirector.lua",
                             "assets/scripts/ShrineDirector.lua", "assets/scripts/ShrineDirector.lua",
                             AssetKind::LuaScript, false, -1, 2480u,
                             "Lua 5.4 Gameplay & VFX Script | Double-click to open in External IDE"});
    studioAssets_.push_back({"uid://vrm_victoria_rubin", "Victoria_Rubin.vrm",
                             "assets/models/Victoria_Rubin.vrm", "assets/models/Victoria_Rubin.vrm",
                             AssetKind::VrmCharacter, false, -1, 14820000u,
                             "VRM 0.0/1.0 Humanoid Rig (CC0) | 58 Morphs + SpringBones + 2D SDF"});
    studioAssets_.push_back({"uid://scn_twilight_shrine", "SakuraTwilightShrine.scene",
                             "assets/scenes/SakuraTwilightShrine.sakuscene.yaml",
                             "assets/scenes/SakuraTwilightShrine.sakuscene.yaml",
                             AssetKind::Mesh, false, -1, 3120u,
                             "Scene Asset | Preset: Sakura Twilight Shrine + Sun Flare"});
    studioAssets_.push_back({"uid://aud_heroine_voice", "Voice_SakuraHeroine.wav",
                             "assets/audio/Voice_SakuraHeroine.wav", "",
                             AssetKind::AudioWav, false, -1, 176400u,
                             "44.1 kHz Mono PCM16 | Live 512-pt FFT Lip-Sync Stream"});
    studioAssets_.push_back({"uid://anm_crimson_finisher", "CrimsonFinisher.anim",
                             "assets/timelines/arcsys_crimson_finisher.yaml",
                             "assets/timelines/arcsys_crimson_finisher.yaml",
                             AssetKind::Animation, false, -1, 1890u,
                             "Humanoid Retargetable Clip | 2.40s (60 FPS)"});
    studioAssets_.push_back({"uid://pak_liveupdate", "SakuraShrineChronicles.sakupak",
                             "build/packages/SakuraShrineChronicles.sakupak",
                             "build/packages/SakuraShrineChronicles.sakupak",
                             AssetKind::PackageArchive, false, -1, lastBuiltPakBytes_,
                             "Defold-Style Compressed Bundle Archive | FNV-1a Verified"});
}

void SakuraEditorLayer::PopulateAssetThumbnails() {
    assetThumbnails_.clear();
    // 5 VFX Flipbook Sprite Sheet Atlases
    for (int k = 0; k < static_cast<int>(VfxSpriteKind::Count); ++k) {
        assetThumbnails_.push_back(makeImageFromImageData(vfxSprites_.atlas(static_cast<VfxSpriteKind>(k)), 80u));
    }
    // First 4 Material preview spheres
    for (std::size_t i = 0; i < materialRegistry_.materials().size() && i < 4u; ++i) {
        const auto& mat = materialRegistry_.materials()[i];
        const ShaderGraph* sg = &shaderGraphs_[0];
        for (const auto& g : shaderGraphs_) {
            if (g.name == mat.shaderGraphName) { sg = &g; break; }
        }
        const auto px = sg->renderPreviewSphereRGBA(80u, 0.7f, &mat.propertyOverrides,
                                                    &vfxSprites_.atlas(VfxSpriteKind::FireFlameFlipbook));
        assetThumbnails_.push_back(std::make_shared<Walnut::Image>(80u, 80u, Walnut::ImageFormat::RGBA, px.data()));
    }
}

void SakuraEditorLayer::RefreshShaderPreview() {
    if (shaderGraphs_.empty()) return;
    activeGraphIdx_ = std::min(activeGraphIdx_, shaderGraphs_.size() - 1u);
    const auto px = shaderGraphs_[activeGraphIdx_].renderPreviewSphereRGBA(
        128u, simTime_, nullptr, &vfxSprites_.atlas(VfxSpriteKind::FireFlameFlipbook));
    if (shaderPreviewImage_ != nullptr) {
        shaderPreviewImage_->SetData(px.data());
    }
    cachedGlslSource_ = shaderGraphs_[activeGraphIdx_].compileToGLSL();
}

void SakuraEditorLayer::RefreshViewportRender() {
    std::vector<MeshData> vfxMeshes;
    for (const auto& em : emitters_) {
        vfxMeshes.push_back(em.buildBillboardMesh(viewportSettings_.camera.position));
    }
    const MeshData meadowMesh = meadowHair_.buildMesh();

    const Vec3 sunDir = normalize(Vec3{0.42f, 0.78f, 0.46f});
    std::vector<MeshData> worldOpaqueMeshes;
    if (showTerrainAndShrine_) {
        worldOpaqueMeshes.push_back(cachedTerrainMesh_);
        worldOpaqueMeshes.push_back(cachedToriiMesh_);
        const auto& snaps = joltPhysics_.bodySnapshots();
        worldOpaqueMeshes.push_back(buildJoltRigidBodiesVisualMesh(snaps.data(), snaps.size()));
    }

    // Shade the 3D `Shader Preview Sphere` GameObject LIVE using its assigned Material + ShaderGraph!
    MeshData worldOrbMesh{};
    if (const auto* orbTr = ecs_.transforms.get(shaderOrbEntity_)) {
        const Mat4 orbWorld = translation(orbTr->translationLocal) * scaling(orbTr->scaleLocal);
        MeshData shadedLocalOrb = cachedShaderSphereMesh_;
        const std::string matName = materialRegistry_.getEntityMaterialName(shaderOrbEntity_);
        if (const MaterialAsset* mat = materialRegistry_.findByName(matName)) {
            const ShaderGraph* boundGraph = &shaderGraphs_[0];
            for (const auto& sg : shaderGraphs_) {
                if (sg.name == mat->shaderGraphName) { boundGraph = &sg; break; }
            }
            MaterialRegistry::shadeMeshWithMaterial(
                shadedLocalOrb, orbWorld, *mat, *boundGraph,
                viewportSettings_.camera.position, sunDir, simTime_,
                &vfxSprites_.atlas(VfxSpriteKind::FireFlameFlipbook));
        }
        worldOrbMesh = transformMeshToWorld(shadedLocalOrb, orbWorld);
        worldOpaqueMeshes.push_back(worldOrbMesh);
    }

    // Optional Living World NPC crowd proxy meshes
    if (renderLivingNpcProxies_) {
        auto npcMeshes = gtaNpcs_.buildDebugCrowdMeshes();
        for (auto& nm : npcMeshes) worldOpaqueMeshes.push_back(std::move(nm));
    }

    sceneBvh_.clear();
    if (showTerrainAndShrine_) {
        sceneBvh_.appendMesh(cachedToriiMesh_, Mat4::identity(), {0.88f, 0.19f, 0.22f}, 9000u);
    }
    if (!worldOrbMesh.indices.empty()) {
        sceneBvh_.appendMesh(worldOrbMesh, Mat4::identity(), {0.2f, 0.9f, 1.0f}, 9500u);
    }
    for (std::size_t mi = 0u; mi < rig_.scene.meshes.size(); ++mi) {
        if (!rig_.scene.meshes[mi].indices.empty()) {
            sceneBvh_.appendMesh(rig_.scene.meshes[mi], rig_.lastRootMatrix, {0.92f, 0.74f, 0.84f}, static_cast<std::uint32_t>(mi));
        }
    }
    sceneBvh_.buildSAH();

    const float aspect = static_cast<float>(viewportSettings_.width) / std::max(1.0f, static_cast<float>(viewportSettings_.height));
    const Mat4 viewMat = lookAt(viewportSettings_.camera.position, viewportSettings_.camera.target, {0.0f, 1.0f, 0.0f});
    const Mat4 projMat = perspective(radians(viewportSettings_.camera.verticalFovDeg), aspect, 0.1f, 80.0f);
    const Mat4 vpMat = projMat * viewMat;

    asyncCompute_.resetFrame();
    const std::uint64_t tCluster = asyncCompute_.enqueueComputePass("ClusteredForwardPlus_1024", 0u, [&]() {
        auto swarm = ClusteredLightGrid::generateShrineLanternSwarm(activeLanternLightCount_, simTime_);
        clusteredLights_.assignLights(swarm, viewMat, radians(viewportSettings_.camera.verticalFovDeg), aspect, 0.1f, 80.0f);
    });
    const std::uint64_t tCsm = asyncCompute_.enqueueComputePass("CSM_4Split", tCluster, [&]() {
        if (enable4CascadeCSM_) {
            csmShadows_.updateCascades(viewMat, radians(viewportSettings_.camera.verticalFovDeg), aspect, 0.1f, 45.0f, sunDir);
            csmShadows_.clearDepth();
            for (const auto& om : worldOpaqueMeshes) {
                csmShadows_.rasterizeMesh(om, Mat4::identity());
            }
        }
    });
    const std::uint64_t tDdgi = asyncCompute_.enqueueComputePass("DDGI_Probes", tCluster, [&]() {
        if (enableDDGIBounce_) {
            ddgiVolume_.updateProbes(sceneBvh_, sunDir, {1.0f, 0.92f, 0.88f},
                                     {0.25f, 0.35f, 0.65f}, {0.15f, 0.12f, 0.18f}, 0u);
        }
    });
    asyncCompute_.enqueueComputePass("Meshlet_Cull", std::max(tCsm, tDdgi), [&]() {
        MeshletCullStats mStats{};
        (void)MeshletClusterizer::cullMeshletsTaskShader(
            MeshletClusterizer::buildMeshlets(cachedToriiMesh_), Mat4::identity(), vpMat,
            viewportSettings_.camera.position, nullptr, &mStats);
        latestMeshletStats_ = mStats;
    });
    asyncCompute_.executeQueuedPasses(jobSystem_);

    viewportSettings_.elapsedSeconds = simTime_;
    viewportSettings_.extraAdditiveVfxMeshes = &vfxMeshes;
    viewportSettings_.hairMeadowMesh = &meadowMesh;
    viewportSettings_.extraOpaqueWorldMeshes = &worldOpaqueMeshes;
    viewportSettings_.hybridRayBvh = &sceneBvh_;
    viewportSettings_.clusteredLights = &clusteredLights_;
    viewportSettings_.cascadedShadows = enable4CascadeCSM_ ? &csmShadows_ : nullptr;
    viewportSettings_.ddgiVolume = enableDDGIBounce_ ? &ddgiVolume_ : nullptr;
    viewportSettings_.outVrsTelemetry = &latestVrsStats_;
    viewportSettings_.navPathDebug = showNavPathOverlay_ ? &activeNavPath_ : nullptr;
    if (enableThreeHeroineParty_) {
        if (!partyDirector_.isInitialized()) partyDirector_.initializeThreeHeroineParty(rig_);
        viewportSettings_.companionPartyRigs = &partyDirector_.companionRigPointers();
    } else {
        viewportSettings_.companionPartyRigs = nullptr;
    }

    renderer::ImageRGBA8 frame = swRenderer_.renderFrame(rig_, viewportSettings_);

    // 1. Composite Real 4x4 RGBA8 Sprite-Sheet Flipbook VFX (Fire, Volumetric Smoke & Sci-Fi Plasma)!
    if (const auto* cfTr = ecs_.transforms.get(campfireVfxEntity_); cfTr && !flipbookEmitters_.empty()) {
        flipbookEmitters_[0].worldPosition = cfTr->translationLocal;
    }
    if (const auto* plTr = ecs_.transforms.get(plasmaVfxEntity_); plTr && flipbookEmitters_.size() > 1u) {
        flipbookEmitters_[1].worldPosition = plTr->translationLocal;
    }
    for (const auto& fe : flipbookEmitters_) {
        fe.compositeFlipbookSpritesOnto(frame, vpMat, viewportSettings_.camera.position, vfxSprites_);
    }

    // 2. Composite Procedural Sun Flare, 12-Ray Starburst, Hexagonal Ghosts & Anamorphic Streak!
    sunFlare_.renderOnto(frame, viewMat, projMat, viewportSettings_.camera.position, nullptr);

    // 3. Draw Crisp Unity-Style #FF8C1A Orange Selection Silhouette Outline around Selected GameObject!
    if (showSelectionOutline_ && selectedEntity_ != INVALID_ENTITY) {
        const int thick = std::clamp(static_cast<int>(std::round(editorPrefs_.selectionOutlineThickness)), 1, 4);
        if (selectedEntity_ == heroineEntity_ || selectedEntity_ == headEntity_ ||
            selectedEntity_ == springHairEntity_ || selectedEntity_ == katanaEntity_) {
            // Use the rig's per-part draw-call matrices so every hair lock / limb / blade silhouette
            // lands on the body instead of drifting when a single root matrix is reused.
            std::vector<MeshData> selMeshes;
            for (const auto& dc : rig_.buildDrawCalls(simTime_)) {
                // Character body / hair / held katana only (skip torii stage props & trails)
                if (!dc.isCharacter || dc.isAdditiveTrail || dc.meshIndex >= rig_.scene.meshes.size()) continue;
                selMeshes.push_back(transformMeshToWorld(rig_.scene.meshes[dc.meshIndex], dc.worldMatrix));
            }
            MeleeCombatSystem::drawMeshSelectionSilhouetteOnto(
                frame, selMeshes, Mat4::identity(), vpMat, editorPrefs_.selectionOutlineColor, thick);
        } else if (selectedEntity_ == shaderOrbEntity_ && !worldOrbMesh.indices.empty()) {
            MeleeCombatSystem::drawMeshSelectionSilhouetteOnto(
                frame, {worldOrbMesh}, Mat4::identity(), vpMat, editorPrefs_.selectionOutlineColor, thick);
        } else if (selectedEntity_ == rootStageEntity_ && showTerrainAndShrine_) {
            MeleeCombatSystem::drawMeshSelectionSilhouetteOnto(
                frame, {cachedToriiMesh_}, Mat4::identity(), vpMat, editorPrefs_.selectionOutlineColor, thick);
        } else if (const auto* selTr = ecs_.transforms.get(selectedEntity_)) {
            const MeshData proxy = transformMeshToWorld(buildSmoothUvSphereMesh(0.28f, 10, 14), translation(selTr->translationLocal));
            MeleeCombatSystem::drawMeshSelectionSilhouetteOnto(
                frame, {proxy}, Mat4::identity(), vpMat, editorPrefs_.selectionOutlineColor, thick);
        }

        // Clean 3-axis Move/Rotate/Scale gizmo handle at selected entity pivot (when HUD overlay isn't covering)
        if (!useRmlGameSuiteOverlay_) {
            if (const auto* selTr = ecs_.transforms.get(selectedEntity_)) {
                viewportGizmo_.operation = static_cast<GizmoOperation>(std::clamp(gizmoMode_, 0, 2));
                viewportGizmo_.drawOntoImage(frame, vpMat, selTr->translationLocal);
            }
        }
    }

    // 4. Optional RmlUi Game UI Overlay
    if (showRmlHudOverlay_) {
        if (useRmlGameSuiteOverlay_) {
            rmlSuite_.tickAndSync(0.0f, simTime_);
            rmlSuite_.renderOnto(frame);
        } else {
            rmlHud_.renderOverlayOnto(frame);
        }
    }

    if (viewportImage_ != nullptr) {
        viewportImage_->Resize(frame.width, frame.height);
        viewportImage_->SetData(frame.pixels.data());
    }

    viewportSettings_.extraAdditiveVfxMeshes = nullptr;
    viewportSettings_.hairMeadowMesh = nullptr;
    viewportSettings_.extraOpaqueWorldMeshes = nullptr;
    viewportSettings_.hybridRayBvh = nullptr;
    viewportSettings_.clusteredLights = nullptr;
    viewportSettings_.cascadedShadows = nullptr;
    viewportSettings_.ddgiVolume = nullptr;
    viewportSettings_.outVrsTelemetry = nullptr;
    viewportSettings_.navPathDebug = nullptr;
    viewportSettings_.companionPartyRigs = nullptr;
}

void SakuraEditorLayer::OnUpdate(float ts) {
    SAKURA_PROFILE_FRAME_BEGIN();
    ++frameCounter_;
    crashReporter_.heartbeatFrame(static_cast<double>(ts) * 1000.0,
        scenePresets_.scenes().empty() ? "SakuraTwilightShrine" : scenePresets_.scenes()[activeSceneIdx_].name);

    if (!isPlaying_) {
        SAKURA_PROFILE_FRAME_END();
        return;
    }

    simTime_ += ts;

    {
        SAKURA_PROFILE_SCOPE("Scene & Lua Scripts", 0x9B5DE5u);
        AnimationEventCallbacks cb{};
        cb.onExpressionTrack = [this](anime::ExpressionPreset p, float w) {
            rig_.expressions.setPresetWeight(p, w);
        };
        cb.onEmitterBurst = [this](Entity, int count) {
            if (emitters_.size() > 1u) emitters_[1].burst(count, emitters_[1].emitterPosition);
        };
        cb.onSoundPlay = [this](Entity, float) { audio_.play(slashSfxInstId_); };
        ecs_.runAnimationUpdateSystem(ts, cb);
        ecs_.updateHierarchy();
        lua_.update(ts);
    }

    {
        SAKURA_PROFILE_SCOPE("3D Audio & FFT Lip-Sync", 0x00BBF9u);
        SoundInstance3D s3d{};
        s3d.listenerPos = viewportSettings_.camera.position;
        s3d.emitterPos = rig_.headWorldPosition;
        audio_.update3D(voiceInstId_, s3d);
        audio_.mixFrame(ts, &rig_.expressions);
    }

    {
        SAKURA_PROFILE_SCOPE("Physics & GTA-AI NPCs", 0x00F5D4u);
        joltPhysics_.stepCharacterController({0.0f, 0.0f, 0.0f}, false, ts);
        joltPhysics_.stepSimulation(ts, 1);
        AnimParameters ap{};
        ap.onGround = joltPhysics_.characterState().onGround;
        animFsm_.update(ts, ap);
        gtaNpcs_.update(ts, rig_.rootWorldPosition, rig_.swordSlashActionMode);
    }

    {
        SAKURA_PROFILE_SCOPE("Character Skinning & Timeline", 0xFEE440u);
        if (timelineSeq_.playing) {
            const auto tf = timelineSeq_.step(ts);
            if (tf.hasCameraOverride) {
                viewportSettings_.camera.position = tf.cameraPos;
                viewportSettings_.camera.target = tf.cameraTarget;
            }
        }
        if (driveArcSysTimeline_) arcSysTimeline_.applyToRig(rig_, simTime_);
        if (enableThreeHeroineParty_) {
            partyDirector_.stepParty(rig_, &joltPhysics_, ts, simTime_, viewportSettings_.camera.position);
        } else {
            if (rig_.vrmCharacter != nullptr) {
                anime::JoltSpringBoneBridge::syncCollidersToVrm(joltPhysics_, *rig_.vrmCharacter, rig_.rootWorldPosition);
            }
            rig_.stepSimulation(ts, simTime_, viewportSettings_.camera.position);
        }
    }

    for (auto& em : emitters_) {
        em.updateCPU(ts, simTime_, weather_, forceFields_, viewportSettings_.camera.position);
    }
    for (auto& fe : flipbookEmitters_) {
        fe.update(ts, simTime_);
    }
    meadowHair_.updateCPU(ts, simTime_, weather_, {0.0f, 0.0f, 0.0f});

    rmlSuite_.tickAndSync(ts, simTime_);
    network_.pumpNetwork(ts);

    if (frameCounter_ == 2u) {
        RefreshShaderPreview();
        RefreshViewportRender();
    }
    SAKURA_PROFILE_FRAME_END();
}

// ============================================================================
// Clean Godot-Minimal / Unity Top Bar (Plain Human Labels, Zero Clutter!)
// ============================================================================
void SakuraEditorLayer::RenderMainMenuBar() {
    if (ImGui::BeginMenu(ICON_PH_FOLDER " File")) {
        if (ImGui::BeginMenu(ICON_PH_SPARKLE " New Scene from Preset")) {
            for (int p = 0; p < 5; ++p) {
                const auto pid = static_cast<ScenePresetId>(p);
                if (ImGui::MenuItem(scenePresetName(pid))) {
                    scenePresets_.createSceneFromPreset(
                        std::string("Scene_") + std::to_string(scenePresets_.scenes().size() + 1u),
                        pid, ecs_, viewportSettings_.skyMood, sunFlare_.settings.enabled);
                    renderLivingNpcProxies_ = (pid == ScenePresetId::LivingTownNpcPlaza);
                    RefreshViewportRender();
                }
            }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem(ICON_PH_FLOPPY_DISK " Save Project & Materials", "Ctrl+S")) {
            materialRegistry_.saveMaterialsYaml("assets/materials/project_materials.sakumat.yaml");
            dialogueGraph_.saveToFile("assets/dialogue/shrine_chronicles.yaml");
            editorPrefs_.saveYaml("assets/editor_preferences.yaml");
        }
        if (ImGui::MenuItem(ICON_PH_PACKAGE " Export Platform Bundle (Defold)...", "Ctrl+B")) {
            showProjectSettingsWindow_ = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem(ICON_PH_POWER " Exit", "Alt+F4")) {
            Walnut::Application::Get().Close();
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu(ICON_PH_SLIDERS_HORIZONTAL " Edit")) {
        if (ImGui::MenuItem("Undo", "Ctrl+Z", false, undoHistory_.canUndo())) {
            undoHistory_.undo();
            RefreshViewportRender();
        }
        if (ImGui::MenuItem("Redo", "Ctrl+Y", false, undoHistory_.canRedo())) {
            undoHistory_.redo();
            RefreshViewportRender();
        }
        if (ImGui::MenuItem("Focus Selected Object", "F", false, selectedEntity_ != INVALID_ENTITY)) {
            FocusCameraOnEntity(selectedEntity_);
        }
        ImGui::Separator();
        if (ImGui::MenuItem(ICON_PH_SLIDERS_HORIZONTAL " Project Settings...")) {
            showProjectSettingsWindow_ = true;
        }
        if (ImGui::MenuItem(ICON_PH_SPARKLE " Editor Preferences...")) {
            showPreferencesWindow_ = true;
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu(ICON_PH_WARNING_DIAMOND " Help")) {
        if (ImGui::MenuItem(ICON_PH_WARNING_DIAMOND " Crash Diagnostics & Send Email Report...")) {
            showCrashReporterWindow_ = true;
        }
        ImGui::EndMenu();
    }

    // Centered Godot 4.6 / Minimal Theme Workspace Switcher Pills!
    const float winW = ImGui::GetWindowWidth();
    const float centerStart = std::max(240.0f, winW * 0.5f - 235.0f);
    ImGui::SameLine(centerStart);

    auto drawWorkspacePill = [&](const char* label, EditorWorkspaceLayout target) {
        const bool active = (layoutMode_ == target);
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.95f, 0.52f, 0.14f, 0.92f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.08f, 0.08f, 0.10f, 1.0f));
        }
        if (ImGui::SmallButton(label)) {
            SetWorkspaceLayout(target);
        }
        if (active) {
            ImGui::PopStyleColor(2);
        }
        ImGui::SameLine();
    };

    drawWorkspacePill(ICON_PH_CUBE " Scene",          EditorWorkspaceLayout::MainSceneStudio);
    drawWorkspacePill(ICON_PH_GAME_CONTROLLER " Game",EditorWorkspaceLayout::PlayableGame1Arena);
    drawWorkspacePill(ICON_PH_SHARE_NETWORK " Shader Graph", EditorWorkspaceLayout::ShaderGraphAndSequencer);
    drawWorkspacePill(ICON_PH_CHAT_CIRCLE_DOTS " Dialogue",  EditorWorkspaceLayout::DialogueAndUiSuite);
    drawWorkspacePill(ICON_PH_GAUGE " Quality", EditorWorkspaceLayout::HairAndAdaptiveQuality);

    if (ImGui::SmallButton(ICON_PH_SLIDERS_HORIZONTAL " Settings")) {
        showProjectSettingsWindow_ = !showProjectSettingsWindow_;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Preferences")) {
        showPreferencesWindow_ = !showPreferencesWindow_;
    }

    const float rightOffset = winW - 210.0f;
    if (rightOffset > centerStart + 430.0f) {
        ImGui::SameLine(rightOffset);
        ImGui::TextColored(ImVec4(0.96f, 0.68f, 0.84f, 1.0f),
                           ICON_PH_FLOWER_LOTUS " Sakura Studio v0.10.0");
    }
}

void SakuraEditorLayer::BuildDockLayout() {
    ImGuiWindow* hostWin = ImGui::FindWindowByName("WalnutDockSpaceHost");
    if (hostWin == nullptr) return;
    const ImGuiID dockspaceId = hostWin->GetID("VulkanAppDockspace");
    const ImGuiViewport* vp = ImGui::GetMainViewport();

    ImGui::DockBuilderRemoveNode(dockspaceId);
    ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspaceId, vp->WorkSize);

    if (layoutMode_ == EditorWorkspaceLayout::MainSceneStudio) {
        // Clutter-Free 4-Zone Unity x Godot-Minimal Layout (No cramped 7-split chaos!)
        ImGuiID dockMain = dockspaceId;
        ImGuiID dockLeft = 0, dockRight = 0, dockBottom = 0;
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Left, 0.18f, &dockLeft, &dockMain);
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Right, 0.27f, &dockRight, &dockMain);
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Down, 0.29f, &dockBottom, &dockMain);

        ImGuiID dockBottomRight = 0;
        ImGui::DockBuilderSplitNode(dockBottom, ImGuiDir_Right, 0.40f, &dockBottomRight, &dockBottom);

        ImGui::DockBuilderDockWindow(ICON_PH_LIST_BULLETS " Hierarchy", dockLeft);
        ImGui::DockBuilderDockWindow(ICON_PH_CUBE " Scene", dockMain);
        ImGui::DockBuilderDockWindow(ICON_PH_SLIDERS_HORIZONTAL " Inspector", dockRight);
        ImGui::DockBuilderDockWindow(ICON_PH_FOLDERS " Assets", dockBottom);
        ImGui::DockBuilderDockWindow(ICON_PH_TERMINAL_WINDOW " Console", dockBottomRight);
        ImGui::DockBuilderDockWindow(ICON_PH_FILM_STRIP " Timeline", dockBottomRight);
        ImGui::DockBuilderDockWindow(ICON_PH_GAUGE " Profiler", dockBottomRight);
        ImGui::DockBuilderDockWindow(ICON_PH_PACKAGE " Build", dockBottomRight);
    } else if (layoutMode_ == EditorWorkspaceLayout::ShaderGraphAndSequencer) {
        ImGuiID dockMain = dockspaceId;
        ImGuiID dockBottom = 0, dockRight = 0;
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Down, 0.28f, &dockBottom, &dockMain);
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Right, 0.35f, &dockRight, &dockMain);

        ImGui::DockBuilderDockWindow(ICON_PH_GRAPH " URP Shader Graph", dockMain);
        ImGui::DockBuilderDockWindow(ICON_PH_CUBE " Scene", dockRight);
        ImGui::DockBuilderDockWindow(ICON_PH_FILM_STRIP " Timeline", dockBottom);
        ImGui::DockBuilderDockWindow(ICON_PH_TERMINAL_WINDOW " Console", dockBottom);
    } else if (layoutMode_ == EditorWorkspaceLayout::DialogueAndUiSuite) {
        ImGuiID dockMain = dockspaceId;
        ImGuiID dockBottom = 0, dockRight = 0;
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Down, 0.26f, &dockBottom, &dockMain);
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Right, 0.42f, &dockRight, &dockMain);

        ImGui::DockBuilderDockWindow(ICON_PH_CHAT_CIRCLE_DOTS " Dialogue Graph", dockMain);
        ImGui::DockBuilderDockWindow(ICON_PH_CUBE " Scene", dockRight);
        ImGui::DockBuilderDockWindow(ICON_PH_TERMINAL_WINDOW " Console", dockBottom);
    } else if (layoutMode_ == EditorWorkspaceLayout::HairAndAdaptiveQuality) {
        ImGuiID dockMain = dockspaceId;
        ImGuiID dockRight = 0;
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Right, 0.44f, &dockRight, &dockMain);

        ImGui::DockBuilderDockWindow(ICON_PH_WIND " Hair Cards & Jiggle", dockMain);
        ImGui::DockBuilderDockWindow(ICON_PH_GAUGE " Adaptive Quality", dockRight);
    } else {
        ImGuiID dockMain = dockspaceId;
        ImGuiID dockBottom = 0, dockRight = 0;
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Down, 0.25f, &dockBottom, &dockMain);
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Right, 0.32f, &dockRight, &dockMain);

        ImGui::DockBuilderDockWindow(ICON_PH_GAME_CONTROLLER " Game", dockMain);
        ImGui::DockBuilderDockWindow(ICON_PH_ROBOT " Game Controls & AI", dockRight);
        ImGui::DockBuilderDockWindow(ICON_PH_TERMINAL_WINDOW " Console", dockBottom);
    }

    ImGui::DockBuilderFinish(dockspaceId);
    dockInitialized_ = true;
}

void SakuraEditorLayer::OnUIRender() {
    const bool justBuiltDock = !dockInitialized_;
    if (!dockInitialized_) BuildDockLayout();

    // Global `F` shortcut to Focus Camera on Selected GameObject (when not typing in a text field!)
    if (!ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F) && selectedEntity_ != INVALID_ENTITY) {
        FocusCameraOnEntity(selectedEntity_);
    }

    if (layoutMode_ == EditorWorkspaceLayout::MainSceneStudio) {
        DrawHierarchyPanel();
        DrawViewportPanel();
        DrawInspectorPanel();
        DrawAssetBrowserPanel();
        DrawConsoleAndLuaPanel();
        DrawTimelineAndAudioPanel();
        DrawTracyProfilerPanel();
        DrawProjectAndNetworkPanel();
        if (justBuiltDock) {
            ImGui::SetWindowFocus(ICON_PH_TERMINAL_WINDOW " Console");
            ImGui::SetWindowFocus(ICON_PH_CUBE " Scene");
        }
    } else if (layoutMode_ == EditorWorkspaceLayout::ShaderGraphAndSequencer) {
        DrawShaderGraphPanel();
        DrawViewportPanel();
        DrawTimelineAndAudioPanel();
        DrawConsoleAndLuaPanel();
        if (justBuiltDock) {
            ImGui::SetWindowFocus(ICON_PH_FILM_STRIP " Timeline");
            ImGui::SetWindowFocus(ICON_PH_GRAPH " URP Shader Graph");
        }
    } else if (layoutMode_ == EditorWorkspaceLayout::DialogueAndUiSuite) {
        DrawDialogueGraphPanel();
        DrawViewportPanel();
        DrawConsoleAndLuaPanel();
    } else if (layoutMode_ == EditorWorkspaceLayout::HairAndAdaptiveQuality) {
        DrawHairCardsLabPanel();
        DrawAdaptiveQualityPanel();
        if (justBuiltDock) {
            ImGui::SetWindowFocus(ICON_PH_GAUGE " Adaptive Quality");
        }
    } else {
        DrawGame1ArenaViewportPanel();
        DrawGame1SystemsInspectorPanel();
        DrawConsoleAndLuaPanel();
    }

    DrawModalsAndSettingsWindows();
}

// ============================================================================
// 1. Complete Hierarchy Panel (Scenes, Presets, Search, Add, Duplicate, Delete, Focus [F])
// ============================================================================
void SakuraEditorLayer::DrawHierarchyPanel() {
    ImGui::Begin(ICON_PH_LIST_BULLETS " Hierarchy");

    // Clean Scene Selector + Preset Create / Delete Row
    const auto& scenes = scenePresets_.scenes();
    if (!scenes.empty()) {
        activeSceneIdx_ = std::clamp(activeSceneIdx_, 0, static_cast<int>(scenes.size()) - 1);
        ImGui::SetNextItemWidth(-64.0f);
        if (ImGui::BeginCombo("##ActiveSceneCombo", scenes[activeSceneIdx_].name.c_str())) {
            for (int i = 0; i < static_cast<int>(scenes.size()); ++i) {
                if (ImGui::Selectable(scenes[i].name.c_str(), i == activeSceneIdx_)) {
                    activeSceneIdx_ = i;
                    viewportSettings_.skyMood = scenes[i].skyMood;
                    sunFlare_.settings.enabled = scenes[i].sunFlareEnabled;
                    RefreshViewportRender();
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("+##NewScn", ImVec2(26.0f, 0.0f))) {
            ImGui::OpenPopup("SceneManagePopup");
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Create or Delete Scene / Load Preset");
        ImGui::SameLine();
        if (ImGui::Button("F##FocusBtn", ImVec2(26.0f, 0.0f)) && selectedEntity_ != INVALID_ENTITY) {
            FocusCameraOnEntity(selectedEntity_);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Focus Camera on Selected Object (Shortcut: F)");
    }

    if (ImGui::BeginPopup("SceneManagePopup")) {
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.25f, 1.0f), "Scene Manager & Presets");
        ImGui::InputText("Scene Name", newSceneNameBuf_, sizeof(newSceneNameBuf_));
        for (int p = 0; p < 5; ++p) {
            const auto pid = static_cast<ScenePresetId>(p);
            if (ImGui::MenuItem((std::string("Create: ") + scenePresetName(pid)).c_str())) {
                ECSWorld presetWorld;
                scenePresets_.createSceneFromPreset(newSceneNameBuf_, pid, presetWorld,
                                                    viewportSettings_.skyMood, sunFlare_.settings.enabled);
                activeSceneIdx_ = static_cast<int>(scenePresets_.scenes().size()) - 1;
                renderLivingNpcProxies_ = (pid == ScenePresetId::LivingTownNpcPlaza);
                RefreshViewportRender();
            }
        }
        ImGui::Separator();
        if (scenes.size() > 1u && ImGui::MenuItem("Delete Current Scene")) {
            scenePresets_.deleteScene(scenes[activeSceneIdx_].name);
            activeSceneIdx_ = 0;
        }
        ImGui::EndPopup();
    }

    // Search Filter + `+ Add Object` Menu
    ImGui::SetNextItemWidth(-68.0f);
    ImGui::InputTextWithHint("##Filter", "Search objects...", hierarchyFilter_, sizeof(hierarchyFilter_));
    ImGui::SameLine();
    if (ImGui::Button("+ Add", ImVec2(60.0f, 0.0f))) {
        ImGui::OpenPopup("AddGameObjectPopup");
    }

    if (ImGui::BeginPopup("AddGameObjectPopup")) {
        if (ImGui::MenuItem(ICON_PH_CUBE " Empty Object")) {
            SelectEntity(ecs_.createEntity("Empty Object", rootStageEntity_));
        }
        if (ImGui::MenuItem(ICON_PH_SPARKLE " Fire & Smoke Flipbook VFX")) {
            const Entity e = ecs_.createEntity("Fire & Smoke Emitter", rootStageEntity_);
            flipbookEmitters_.push_back(FlipbookVfxEmitter::createPreset(AaaVfxPreset::CampfireFlameAndSmoke, {0.0f, 0.1f, 0.6f}));
            SelectEntity(e);
        }
        if (ImGui::MenuItem(ICON_PH_LIGHTNING " Sci-Fi Plasma Core VFX")) {
            const Entity e = ecs_.createEntity("Sci-Fi Plasma Emitter", rootStageEntity_);
            flipbookEmitters_.push_back(FlipbookVfxEmitter::createPreset(AaaVfxPreset::SciFiPlasmaCoreAnomaly, {0.6f, 0.3f, 0.5f}));
            SelectEntity(e);
        }
        if (ImGui::MenuItem(ICON_PH_USERS_THREE " Living World NPC (GTA-AI)")) {
            const std::string nm = "NPC_Citizen_" + std::to_string(gtaNpcs_.npcs().size() + 1u);
            gtaNpcs_.spawnNpc(nm, GtaNpcArchetype::CuriousTourist, {0.5f, 0.0f, 1.2f});
            renderLivingNpcProxies_ = true;
            SelectEntity(ecs_.createEntity(nm, rootStageEntity_));
        }
        ImGui::EndPopup();
    }

    ImGui::Separator();

    ImGui::BeginChild("HierarchyTreeScroll", ImVec2(0.0f, -26.0f));
    auto drawNode = [&](auto& self, Entity e) -> void {
        NameComponent* nm = ecs_.names.get(e);
        if (nm == nullptr) return;
        if (hierarchyFilter_[0] != '\0' && nm->name.find(hierarchyFilter_) == std::string::npos) {
            for (Entity c : ecs_.getChildren(e)) self(self, c);
            return;
        }

        const auto children = ecs_.getChildren(e);
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen;
        if (children.empty()) flags |= ImGuiTreeNodeFlags_Leaf;
        const bool isSel = (selectedEntity_ == e);
        if (isSel) flags |= ImGuiTreeNodeFlags_Selected;

        if (isSel) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.64f, 0.22f, 1.0f)); // Unity Selection Orange!
        const bool open = ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<uintptr_t>(e)), flags, "%s", nm->name.c_str());
        if (isSel) ImGui::PopStyleColor();

        if (ImGui::IsItemClicked()) {
            SelectEntity(e);
        }
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            FocusCameraOnEntity(e);
        }
        if (ImGui::BeginPopupContextItem()) {
            if (ImGui::MenuItem("Focus Camera (F)")) FocusCameraOnEntity(e);
            if (ImGui::MenuItem("Duplicate Object")) {
                const Entity dup = ecs_.createEntity(nm->name + " (Copy)", rootStageEntity_);
                if (const auto* srcTr = ecs_.transforms.get(e)) {
                    if (auto* dstTr = ecs_.transforms.get(dup)) {
                        dstTr->translationLocal = srcTr->translationLocal + Vec3{0.35f, 0.0f, 0.0f};
                    }
                }
                SelectEntity(dup);
            }
            if (e != rootStageEntity_ && e != heroineEntity_ && ImGui::MenuItem("Delete Object")) {
                ecs_.destroyEntity(e);
                selectedEntity_ = heroineEntity_;
                RefreshViewportRender();
                ImGui::EndPopup();
                if (open) ImGui::TreePop();
                return;
            }
            ImGui::EndPopup();
        }
        if (open) {
            for (Entity c : children) self(self, c);
            ImGui::TreePop();
        }
    };

    drawNode(drawNode, rootStageEntity_);
    ImGui::EndChild();

    ImGui::TextDisabled("%zu Objects  |  %zu Living NPCs", ecs_.names.getCount(), gtaNpcs_.npcs().size());
    ImGui::End();
}

// ============================================================================
// 2. Clutter-Free 3D Scene Viewport (Pill Bar + Orange Selection Outline + `F` Focus)
// ============================================================================
void SakuraEditorLayer::DrawViewportPanel() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 6.0f));
    ImGui::Begin(ICON_PH_CUBE " Scene");

    // Clean, Human-Readable Godot-Minimal Pill Bar (Zero Jargon!)
    if (ImGui::Button(isPlaying_ ? (ICON_PH_PAUSE " Pause") : (ICON_PH_PLAY " Play"), ImVec2(72.0f, 0.0f))) {
        isPlaying_ = !isPlaying_;
        if (isPlaying_ && editorPrefs_.clearConsoleOnPlay) lua_.backlog().clear();
    }
    ImGui::SameLine();

    auto gizmoBtn = [&](const char* lbl, int mode) {
        const bool sel = (gizmoMode_ == mode);
        if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.95f, 0.52f, 0.14f, 0.85f));
        if (ImGui::SmallButton(lbl)) { gizmoMode_ = mode; RefreshViewportRender(); }
        if (sel) ImGui::PopStyleColor();
        ImGui::SameLine();
    };
    gizmoBtn("Move", 0);
    gizmoBtn("Rotate", 1);
    gizmoBtn("Scale", 2);

    if (ImGui::SmallButton(ICON_PH_COMPASS " Focus [F]") && selectedEntity_ != INVALID_ENTITY) {
        FocusCameraOnEntity(selectedEntity_);
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Outline", &showSelectionOutline_)) RefreshViewportRender();
    ImGui::SameLine();
    if (ImGui::Checkbox("Sun Flare", &sunFlare_.settings.enabled)) RefreshViewportRender();
    ImGui::SameLine();
    if (ImGui::Checkbox("NPC Crowd", &renderLivingNpcProxies_)) RefreshViewportRender();
    ImGui::SameLine();
    if (ImGui::Checkbox("Game UI", &showRmlHudOverlay_)) RefreshViewportRender();

    ImGui::SameLine();
    ImGui::SetNextItemWidth(130.0f);
    const char* kLightingPresets[] = {"Twilight Shrine", "Golden Sunset", "Neon Cyber Night"};
    if (ImGui::Combo("##LightingMood", &viewportSettings_.skyMood, kLightingPresets, 3)) {
        RefreshViewportRender();
    }

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if (avail.x > 32.0f && avail.y > 32.0f && viewportImage_ != nullptr) {
        const ImVec2 imgPos = ImGui::GetCursorScreenPos();
        ImGui::Image(viewportImage_->GetTextureID(), avail);

        if (ImGui::IsItemHovered() || viewportGizmo_.isDragging()) {
            const ImVec2 mp = ImGui::GetMousePos();
            const Vec2 localMouse{
                (mp.x - imgPos.x) * (static_cast<float>(viewportSettings_.width) / std::max(1.0f, avail.x)),
                (mp.y - imgPos.y) * (static_cast<float>(viewportSettings_.height) / std::max(1.0f, avail.y))};
            const Vec2 vpPx{static_cast<float>(viewportSettings_.width), static_cast<float>(viewportSettings_.height)};
            const float aspect = vpPx.x / std::max(1.0f, vpPx.y);
            const Mat4 vpMat = perspective(radians(viewportSettings_.camera.verticalFovDeg), aspect, 0.1f, 80.0f) *
                               lookAt(viewportSettings_.camera.position, viewportSettings_.camera.target, {0.0f, 1.0f, 0.0f});

            if (showRmlHudOverlay_ && useRmlGameSuiteOverlay_) {
                rmlSuite_.processMouseMove(static_cast<int>(localMouse.x), static_cast<int>(localMouse.y));
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    rmlSuite_.processMouseButtonDown(0);
                    rmlSuite_.processMouseButtonUp(0);
                    RefreshViewportRender();
                }
            } else if (auto* selTr = ecs_.transforms.get(selectedEntity_)) {
                viewportGizmo_.hoveredAxis = viewportGizmo_.hitTestHandles(localMouse, vpPx, vpMat, selTr->translationLocal);
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    if (viewportGizmo_.hoveredAxis != GizmoAxis::None) {
                        TransformSnapshot initSnap{selTr->translationLocal, {0.0f, 0.0f, 0.0f}, selTr->scaleLocal};
                        viewportGizmo_.beginDrag(viewportGizmo_.hoveredAxis, localMouse, initSnap);
                    } else {
                        const Ray pickRay = SceneBVH::unprojectScreenRay(localMouse.x, localMouse.y, vpPx.x, vpPx.y, inverse(vpMat));
                        const RayHit hit = sceneBvh_.raycastClosest(pickRay);
                        if (hit.hit) {
                            if (hit.entityOrInstanceId == 9500u) SelectEntity(shaderOrbEntity_);
                            else if (hit.entityOrInstanceId >= 9000u) SelectEntity(rootStageEntity_);
                            else SelectEntity(heroineEntity_);
                        }
                    }
                }
                if (viewportGizmo_.isDragging() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                    const TransformSnapshot cur = viewportGizmo_.updateDrag(localMouse, vpPx, vpMat);
                    selTr->translationLocal = cur.position;
                    selTr->scaleLocal = cur.scale;
                    ecs_.updateHierarchy();
                    RefreshViewportRender();
                }
                if (viewportGizmo_.isDragging() && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
                    const TransformSnapshot fin = viewportGizmo_.updateDrag(localMouse, vpPx, vpMat);
                    const Entity targetEnt = selectedEntity_;
                    viewportGizmo_.endDragAndCommit("Transform", fin, [this, targetEnt](const TransformSnapshot& s) {
                        if (auto* t = ecs_.transforms.get(targetEnt)) {
                            t->translationLocal = s.position;
                            t->scaleLocal = s.scale;
                            ecs_.updateHierarchy();
                        }
                    }, undoHistory_);
                    RefreshViewportRender();
                }
            }
        }
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

// ============================================================================
// 3. Complete Unity-Style Inspector (Transform + Material/ShaderGraph Binding +
//    VFX & Sun Flare + Anim Retargeting + GTA-AI NPCs + External IDE Script)
// ============================================================================
void SakuraEditorLayer::DrawInspectorPanel() {
    ImGui::Begin(ICON_PH_SLIDERS_HORIZONTAL " Inspector");

    if (NameComponent* nm = ecs_.names.get(selectedEntity_)) {
        char nameBuf[96]{};
        std::snprintf(nameBuf, sizeof(nameBuf), "%s", nm->name.c_str());
        ImGui::SetNextItemWidth(-74.0f);
        if (ImGui::InputText("##ObjName", nameBuf, sizeof(nameBuf))) {
            nm->name = nameBuf;
        }
        ImGui::SameLine();
        if (ImGui::Button("Focus [F]", ImVec2(68.0f, 0.0f))) {
            FocusCameraOnEntity(selectedEntity_);
        }
    }
    ImGui::Separator();

    // Card 1: Transform
    if (ImGui::CollapsingHeader(ICON_PH_COMPASS " Transform", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (TransformComponent* tr = ecs_.transforms.get(selectedEntity_)) {
            float pos[3] = {tr->translationLocal.x, tr->translationLocal.y, tr->translationLocal.z};
            float scl[3] = {tr->scaleLocal.x, tr->scaleLocal.y, tr->scaleLocal.z};
            if (ImGui::DragFloat3("Position", pos, 0.04f, -20.0f, 20.0f, "%.2f")) {
                tr->translationLocal = {pos[0], pos[1], pos[2]};
                ecs_.updateHierarchy();
                RefreshViewportRender();
            }
            if (ImGui::DragFloat3("Scale", scl, 0.02f, 0.1f, 8.0f, "%.2f")) {
                tr->scaleLocal = {scl[0], scl[1], scl[2]};
                ecs_.updateHierarchy();
                RefreshViewportRender();
            }
        }
    }

    // Card 2: Surface Material & Unity URP Shader Graph Assignment!
    if (ImGui::CollapsingHeader(ICON_PH_SPARKLE " Surface Material & Shader Graph", ImGuiTreeNodeFlags_DefaultOpen)) {
        const Entity matTarget = (selectedEntity_ == shaderOrbEntity_) ? shaderOrbEntity_ : selectedEntity_;
        std::string curMatName = materialRegistry_.getEntityMaterialName(matTarget);
        if (curMatName.empty()) curMatName = materialRegistry_.materials().front().name;

        if (ImGui::BeginCombo("Assigned Material", curMatName.c_str())) {
            for (const auto& m : materialRegistry_.materials()) {
                const bool sel = (m.name == curMatName);
                if (ImGui::Selectable(m.name.c_str(), sel)) {
                    materialRegistry_.assignMaterialToEntity(matTarget, m.name);
                    // Also preview it immediately on the 3D Shader Sphere if another object was selected
                    materialRegistry_.assignMaterialToEntity(shaderOrbEntity_, m.name);
                    RefreshViewportRender();
                }
            }
            ImGui::EndCombo();
        }

        if (MaterialAsset* mat = materialRegistry_.findByName(curMatName)) {
            if (ImGui::BeginCombo("Shader Graph", mat->shaderGraphName.c_str())) {
                for (std::size_t gi = 0; gi < shaderGraphs_.size(); ++gi) {
                    if (ImGui::Selectable(shaderGraphs_[gi].name.c_str(), shaderGraphs_[gi].name == mat->shaderGraphName)) {
                        mat->shaderGraphName = shaderGraphs_[gi].name;
                        activeGraphIdx_ = gi;
                        RefreshShaderPreview();
                        RefreshViewportRender();
                    }
                }
                ImGui::EndCombo();
            }

            // Render exposed Blackboard properties for this Material!
            for (const auto& sg : shaderGraphs_) {
                if (sg.name != mat->shaderGraphName) continue;
                for (const auto& prop : sg.blackboard) {
                    Vec4 val = mat->getPropertyOrDefault(prop);
                    if (prop.type == ShaderPinType::Vec4) {
                        float col[3] = {val.x, val.y, val.z};
                        if (ImGui::ColorEdit3(prop.name.c_str(), col)) {
                            mat->setProperty(prop.referenceName, {col[0], col[1], col[2], 1.0f});
                            RefreshViewportRender();
                        }
                    } else {
                        if (ImGui::SliderFloat(prop.name.c_str(), &val.x, prop.minLimit, prop.maxLimit)) {
                            mat->setProperty(prop.referenceName, val);
                            RefreshViewportRender();
                        }
                    }
                }
            }

            if (ImGui::SmallButton(ICON_PH_SHARE_NETWORK " Edit in Shader Graph")) {
                SetWorkspaceLayout(EditorWorkspaceLayout::ShaderGraphAndSequencer);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("+ Duplicate Material")) {
                const std::size_t idx = materialRegistry_.createMaterial(mat->name + "_Copy", mat->shaderGraphName);
                materialRegistry_.assignMaterialToEntity(shaderOrbEntity_, materialRegistry_.materials()[idx].name);
                RebuildStudioAssetCatalog();
                PopulateAssetThumbnails();
                RefreshViewportRender();
            }
        }
    }

    // Card 3: AAA Sprite Flipbook VFX & Sun Lens Flare
    if (ImGui::CollapsingHeader(ICON_PH_SUN " AAA VFX Sprites & Sun Flare", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (!flipbookEmitters_.empty()) {
            int p0 = static_cast<int>(flipbookEmitters_[0].preset);
            const char* kPresetNames[6] = {
                "Fire & Smoke Campfire", "Fireball & Shockwave", "Sakura Mystic Vortex",
                "Sci-Fi Plasma Anomaly", "Sci-Fi Hex Shield",    "Sci-Fi Ion Thruster"};
            if (ImGui::Combo("Left VFX Preset", &p0, kPresetNames, 6)) {
                flipbookEmitters_[0] = FlipbookVfxEmitter::createPreset(static_cast<AaaVfxPreset>(p0), flipbookEmitters_[0].worldPosition);
                RefreshViewportRender();
            }
            if (ImGui::SmallButton("Trigger VFX Burst")) {
                for (auto& fe : flipbookEmitters_) fe.burst(24);
                RefreshViewportRender();
            }
        }
        ImGui::SameLine();
        if (ImGui::Checkbox("Sun Lens Flare", &sunFlare_.settings.enabled)) RefreshViewportRender();
        if (sunFlare_.settings.enabled) {
            if (ImGui::SliderFloat("Flare Intensity", &sunFlare_.settings.intensity, 0.0f, 1.5f, "%.2f")) {
                RefreshViewportRender();
            }
            if (ImGui::SliderFloat("Anamorphic Streak", &sunFlare_.settings.anamorphicStreak, 0.0f, 1.0f, "%.2f")) {
                RefreshViewportRender();
            }
        }
    }

    // Card 4: Humanoid Animation Retargeting & Facial Lip-Sync
    if (ImGui::CollapsingHeader(ICON_PH_FILM_STRIP " Animation Retargeting & Lip-Sync")) {
        const char* kRigLabels[4] = {
            "Victoria Standard (162 cm)",
            "Astral Boss Samurai (235 cm)",
            "Chibi Kodama Spirit (112 cm)",
            "Mixamo External Rig (178 cm)"};
        ImGui::Combo("Retarget Target Rig", &activeRetargetTargetIdx_, kRigLabels, 4);
        const HumanoidPoseSample retargeted = HumanoidAnimRetargeter::retargetPose(
            animFsm_.evaluatedPose(), retargetProfiles_[0], retargetProfiles_[activeRetargetTargetIdx_]);
        ImGui::TextDisabled("Hip Scale: %.2fx | Root Vel: (%.2f, %.2f) | Shoulder Comp: %.2f rad",
                            retargetProfiles_[activeRetargetTargetIdx_].hipHeightMeters / retargetProfiles_[0].hipHeightMeters,
                            retargeted.rootMotionVel.x, retargeted.rootMotionVel.z,
                            retargetProfiles_[activeRetargetTargetIdx_].shoulderAPoseOffsetRad);

        float happy = rig_.expressions.getPresetWeight(anime::ExpressionPreset::Happy);
        if (ImGui::SliderFloat("Smile Expression", &happy, 0.0f, 1.0f)) {
            rig_.expressions.setPresetWeight(anime::ExpressionPreset::Happy, happy);
            RefreshViewportRender();
        }
        const auto& ls = audio_.latestLipSync();
        ImGui::TextDisabled("Live Voice Lip-Sync Vowel: [%s] (Aa %.2f / Oh %.2f)",
                            ls.dominantPhoneme, ls.weightAa, ls.weightOh);
    }

    // Card 5: GTA VI-Inspired Living World NPC AI Director
    if (ImGui::CollapsingHeader(ICON_PH_USERS_THREE " Living World NPCs (GTA-AI)")) {
        ImGui::SliderFloat("Time of Day (h)", &gtaNpcs_.timeOfDayHours, 0.0f, 23.9f, "%.1f:00");
        ImGui::Checkbox("Rain Weather (NPCs Seek Canopy)", &gtaNpcs_.isRaining);
        if (ImGui::SmallButton("Stimulus: Katana Clash")) {
            gtaNpcs_.broadcastStimulus({WorldStimulusEvent::Kind::KatanaSlash, rig_.rootWorldPosition, 12.0f, 0.82f});
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Stimulus: VFX Spectacle")) {
            gtaNpcs_.broadcastStimulus({WorldStimulusEvent::Kind::VfxSpectacle, {0.0f, 0.0f, 0.0f}, 14.0f, 0.2f});
        }
        for (std::size_t i = 0; i < std::min<std::size_t>(3u, gtaNpcs_.npcs().size()); ++i) {
            const auto& n = gtaNpcs_.npcs()[i];
            ImGui::BulletText("%s: %s (Fear %.0f%%)", n.name.c_str(), gtaNpcEmotionName(n.emotion), n.fearLevel * 100.0f);
        }
    }

    // Card 6: Attached Script -> Launch External IDE!
    if (ImGui::CollapsingHeader(ICON_PH_FILE_CODE " Script (ShrineDirector.lua)", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextDisabled("Attached: assets/scripts/ShrineDirector.lua");
        if (ImGui::Button(ICON_PH_FILE_CODE " Open in External IDE", ImVec2(-1.0f, 0.0f))) {
            ExternalIdeLauncher::openScriptInIde(editorPrefs_, "assets/scripts/ShrineDirector.lua", 1, &lastIdeStatusToast_);
        }
        if (!lastIdeStatusToast_.empty()) {
            ImGui::TextColored(ImVec4(0.52f, 0.92f, 0.76f, 1.0f), "%s", lastIdeStatusToast_.c_str());
        }
    }

    ImGui::Spacing();
    if (ImGui::Button("+ Add Component", ImVec2(-1.0f, 0.0f))) {
        ImGui::OpenPopup("AddComponentPopup");
    }
    if (ImGui::BeginPopup("AddComponentPopup")) {
        if (ImGui::MenuItem("Material Override")) {
            materialRegistry_.assignMaterialToEntity(selectedEntity_, "Mat_SciFiCyberHologram");
        }
        if (ImGui::MenuItem("Lua Script Component")) {
            ExternalIdeLauncher::openScriptInIde(editorPrefs_, "assets/scripts/ShrineDirector.lua", 1, &lastIdeStatusToast_);
        }
        if (ImGui::MenuItem("3D Spatial Audio Source")) {
            audio_.play(slashSfxInstId_);
        }
        ImGui::EndPopup();
    }

    ImGui::End();
}

// ============================================================================
// 4. Complete Asset Browser (Phosphor Icons on Non-Preview Assets,
//    Mouse Scroll-Wheel Zoom, Asset Details/UID Bar, Double-Click -> External IDE!)
// ============================================================================
void SakuraEditorLayer::DrawAssetBrowserPanel() {
    ImGui::Begin(ICON_PH_FOLDERS " Assets");

    // Top Folder Filter Pills + Mouse Scroll-Wheel Thumbnail Scale Slider
    auto catBtn = [&](const char* lbl, int catVal) {
        const bool sel = (assetCategoryFilter_ == catVal);
        if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.95f, 0.52f, 0.14f, 0.85f));
        if (ImGui::SmallButton(lbl)) assetCategoryFilter_ = catVal;
        if (sel) ImGui::PopStyleColor();
        ImGui::SameLine();
    };
    catBtn("All", -1);
    catBtn("Materials & VFX", static_cast<int>(AssetKind::Material));
    catBtn("Scripts", static_cast<int>(AssetKind::LuaScript));
    catBtn("Models & Scenes", static_cast<int>(AssetKind::VrmCharacter));
    catBtn("Audio", static_cast<int>(AssetKind::AudioWav));

    if (ImGui::SmallButton("+ Material")) {
        materialRegistry_.createMaterial("Mat_Custom_" + std::to_string(materialRegistry_.materials().size() + 1u),
                                         shaderGraphs_[activeGraphIdx_].name);
        RebuildStudioAssetCatalog();
        PopulateAssetThumbnails();
    }
    ImGui::SameLine( std::max(430.0f, ImGui::GetWindowWidth() - 165.0f) );
    ImGui::SetNextItemWidth(112.0f);
    ImGui::SliderFloat("##ThumbZoom", &editorPrefs_.assetThumbnailSize, 52.0f, 148.0f, "%.0f px");
    if (ImGui::IsItemHovered() && std::abs(ImGui::GetIO().MouseWheel) > 0.01f) {
        editorPrefs_.assetThumbnailSize = clamp(editorPrefs_.assetThumbnailSize + ImGui::GetIO().MouseWheel * 10.0f, 52.0f, 148.0f);
    }

    ImGui::Separator();

    // Scrollable Grid Region (Ctrl + Mouse Wheel OR Alt + Mouse Wheel scales thumbnails smoothly!)
    ImGui::BeginChild("AssetCardsScroll", ImVec2(0.0f, -34.0f));
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
        (ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyAlt) &&
        std::abs(ImGui::GetIO().MouseWheel) > 0.01f) {
        editorPrefs_.assetThumbnailSize = clamp(editorPrefs_.assetThumbnailSize + ImGui::GetIO().MouseWheel * 12.0f, 52.0f, 148.0f);
    }

    const float thumbSz = editorPrefs_.assetThumbnailSize;
    const float cardW = thumbSz + 20.0f;
    const int cols = std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x / (cardW + 8.0f)));

    if (ImGui::BeginTable("StudioAssetGrid", cols)) {
        for (std::size_t i = 0; i < studioAssets_.size(); ++i) {
            const auto& item = studioAssets_[i];
            if (assetCategoryFilter_ >= 0) {
                if (assetCategoryFilter_ == static_cast<int>(AssetKind::VrmCharacter)) {
                    if (item.kind != AssetKind::VrmCharacter && item.kind != AssetKind::Mesh && item.kind != AssetKind::Animation) continue;
                } else if (static_cast<int>(item.kind) != assetCategoryFilter_) {
                    continue;
                }
            }

            ImGui::TableNextColumn();
            ImGui::PushID(static_cast<int>(i));

            const bool isSelected = (selectedAssetIdx_ == static_cast<int>(i));
            const ImVec2 cardMin = ImGui::GetCursorScreenPos();
            const ImVec2 cardMax(cardMin.x + cardW, cardMin.y + thumbSz + 42.0f);
            ImDrawList* dl = ImGui::GetWindowDrawList();

            dl->AddRectFilled(cardMin, cardMax,
                              isSelected ? IM_COL32(46, 52, 68, 255) : IM_COL32(24, 27, 35, 240), 6.0f);
            dl->AddRect(cardMin, cardMax,
                        isSelected ? IM_COL32(255, 140, 26, 255) : IM_COL32(50, 56, 72, 180),
                        6.0f, 0, isSelected ? 2.0f : 1.0f);

            ImGui::InvisibleButton("##AssetHit", ImVec2(cardW, thumbSz + 42.0f));
            if (ImGui::IsItemClicked()) {
                selectedAssetIdx_ = static_cast<int>(i);
            }
            // Double-click Lua Script -> Launch Configured External IDE!
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                selectedAssetIdx_ = static_cast<int>(i);
                if (item.kind == AssetKind::LuaScript) {
                    ExternalIdeLauncher::openScriptInIde(editorPrefs_, item.diskPath, 1, &lastIdeStatusToast_);
                } else if (item.kind == AssetKind::Material && item.displayName.find(".mat") != std::string::npos) {
                    const std::string mName = item.displayName.substr(0, item.displayName.find(".mat"));
                    materialRegistry_.assignMaterialToEntity(shaderOrbEntity_, mName);
                    SelectEntity(shaderOrbEntity_);
                }
            }
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.22f, 1.0f), "%s", item.displayName.c_str());
                ImGui::Text("Type: %s  |  UID: %s", plainAssetTypeLabel(item.kind), item.uid.c_str());
                ImGui::Text("Size: %.1f KB  |  %s", static_cast<float>(item.sizeBytes) / 1024.0f, item.metadataSummary.c_str());
                ImGui::TextDisabled("Path: %s", item.virtualPath.c_str());
                ImGui::EndTooltip();
            }

            // Draw either real 2D Image Preview OR Crisp Phosphor Vector Icon Badge!
            const ImVec2 iconMin(cardMin.x + 10.0f, cardMin.y + 7.0f);
            const ImVec2 iconMax(iconMin.x + thumbSz, iconMin.y + thumbSz);
            if (item.hasImagePreview && item.previewImageIdx >= 0 &&
                static_cast<std::size_t>(item.previewImageIdx) < assetThumbnails_.size() &&
                assetThumbnails_[item.previewImageIdx] != nullptr) {
                dl->AddImageRounded(assetThumbnails_[item.previewImageIdx]->GetTextureID(),
                                    iconMin, iconMax, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 5.0f);
            } else {
                ImU32 iconTint = IM_COL32_WHITE;
                const char* phGlyph = phosphorIconForAssetKind(item.kind, iconTint);
                dl->AddRectFilled(iconMin, iconMax, IM_COL32(18, 20, 27, 255), 5.0f);
                dl->AddRect(iconMin, iconMax, (iconTint & 0x00FFFFFFu) | 0x66000000u, 5.0f);
                ImFont* font = ImGui::GetFont();
                const float glyphPx = clamp(thumbSz * 0.44f, 20.0f, 44.0f);
                const ImVec2 gSz = font->CalcTextSizeA(glyphPx, FLT_MAX, 0.0f, phGlyph);
                dl->AddText(font, glyphPx,
                            ImVec2(iconMin.x + (thumbSz - gSz.x) * 0.5f, iconMin.y + (thumbSz - gSz.y) * 0.5f),
                            iconTint, phGlyph);
            }

            // Truncated clean filename label beneath icon
            dl->PushClipRect(ImVec2(cardMin.x + 5.0f, iconMax.y + 3.0f), ImVec2(cardMax.x - 5.0f, cardMax.y - 3.0f), true);
            dl->AddText(ImVec2(cardMin.x + 7.0f, iconMax.y + 4.0f), IM_COL32(226, 230, 240, 255), item.displayName.c_str());
            dl->AddText(ImVec2(cardMin.x + 7.0f, iconMax.y + 19.0f), IM_COL32(132, 146, 174, 255), plainAssetTypeLabel(item.kind));
            dl->PopClipRect();

            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();

    // Persistent Asset Details / Metadata Inspector Footer Bar!
    if (!studioAssets_.empty()) {
        selectedAssetIdx_ = std::clamp(selectedAssetIdx_, 0, static_cast<int>(studioAssets_.size()) - 1);
        const auto& sel = studioAssets_[selectedAssetIdx_];
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.24f, 1.0f), "%s", sel.displayName.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("| %s | %.1f KB | %s | %s",
                            sel.uid.c_str(),
                            static_cast<float>(sel.sizeBytes) / 1024.0f,
                            sel.metadataSummary.c_str(),
                            sel.virtualPath.c_str());
    }
    ImGui::End();
}

// ============================================================================
// 5. Complete Console & Lua REPL Panel
// ============================================================================
void SakuraEditorLayer::DrawConsoleAndLuaPanel() {
    ImGui::Begin(ICON_PH_TERMINAL_WINDOW " Console");

    if (ImGui::SmallButton("All")) consoleFilterLevel_ = -1;
    ImGui::SameLine();
    if (ImGui::SmallButton("Info")) consoleFilterLevel_ = static_cast<int>(BackLogLevel::Info);
    ImGui::SameLine();
    if (ImGui::SmallButton("Scripts")) consoleFilterLevel_ = static_cast<int>(BackLogLevel::Lua);
    ImGui::SameLine();
    if (ImGui::SmallButton("Errors")) consoleFilterLevel_ = static_cast<int>(BackLogLevel::Error);
    ImGui::SameLine();
    if (ImGui::SmallButton("Clear")) lua_.backlog().clear();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(140.0f);
    ImGui::InputTextWithHint("##ConSearch", "Filter logs...", consoleSearchBuf_, sizeof(consoleSearchBuf_));

    ImGui::Separator();
    ImGui::BeginChild("BacklogScroll", ImVec2(0.0f, -30.0f), ImGuiChildFlags_Borders);
    std::string prevMsg;
    for (const BackLogEntry& e : lua_.backlog().entries()) {
        if (consoleFilterLevel_ >= 0 && static_cast<int>(e.level) != consoleFilterLevel_) continue;
        if (consoleSearchBuf_[0] != '\0' && e.message.find(consoleSearchBuf_) == std::string::npos) continue;
        if (editorPrefs_.collapseDuplicateLogs && e.message == prevMsg) continue;
        prevMsg = e.message;

        ImVec4 col(0.84f, 0.87f, 0.93f, 1.0f);
        if (e.level == BackLogLevel::Lua) col = ImVec4(0.54f, 0.90f, 1.0f, 1.0f);
        else if (e.level == BackLogLevel::Error) col = ImVec4(1.0f, 0.42f, 0.42f, 1.0f);
        else if (e.level == BackLogLevel::Packager) col = ImVec4(1.0f, 0.68f, 0.30f, 1.0f);
        ImGui::TextColored(col, "[%05.2fs] %s", e.timestamp, e.message.c_str());
    }
    ImGui::EndChild();

    ImGui::SetNextItemWidth(-76.0f);
    ImGui::InputTextWithHint("##LuaCmd", "Run Lua command...", luaCommandBuf_, sizeof(luaCommandBuf_));
    ImGui::SameLine();
    if (ImGui::Button("Run", ImVec2(68.0f, 0.0f))) {
        lua_.runText(luaCommandBuf_, "=EditorREPL");
    }
    ImGui::End();
}

// ============================================================================
// 6. Full Unity URP ImNodes Shader Graph (Blackboard + 72 URP Nodes + Material Binding!)
// ============================================================================
void SakuraEditorLayer::DrawShaderGraphPanel() {
    ImGui::Begin(ICON_PH_GRAPH " URP Shader Graph");

    // Top Toolbar: Preset Dropdown + Searchable 72-Node `+ Add Node` + `Apply to Selected Object`!
    ImGui::SetNextItemWidth(225.0f);
    if (ImGui::BeginCombo("##GraphPresetCombo", shaderGraphs_[activeGraphIdx_].name.c_str())) {
        for (std::size_t i = 0; i < shaderGraphs_.size(); ++i) {
            const std::string tag = shaderGraphs_[i].isSciFiCategory ? "[Sci-Fi] " : "[Stylized] ";
            if (ImGui::Selectable((tag + shaderGraphs_[i].name).c_str(), activeGraphIdx_ == i)) {
                activeGraphIdx_ = i;
                positionedShaderGraphIdx_ = 999u;
                RefreshShaderPreview();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button(ICON_PH_PLUS_CIRCLE " Add URP Node")) {
        ImGui::OpenPopup("UrpAddNodePopup");
    }
    ImGui::SameLine();
    if (ImGui::Button(ICON_PH_SPARKLE " Create Material & Apply to Selected")) {
        const ShaderGraph& g = shaderGraphs_[activeGraphIdx_];
        const std::string matName = "Mat_" + g.name;
        if (materialRegistry_.findByName(matName) == nullptr) {
            materialRegistry_.createMaterial(matName, g.name);
        }
        materialRegistry_.assignMaterialToEntity(shaderOrbEntity_, matName);
        if (selectedEntity_ != INVALID_ENTITY) {
            materialRegistry_.assignMaterialToEntity(selectedEntity_, matName);
        }
        RebuildStudioAssetCatalog();
        PopulateAssetThumbnails();
        RefreshViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(ICON_PH_FLOPPY_DISK " Save Graph")) {
        const std::string p = "assets/shaders/" + shaderGraphs_[activeGraphIdx_].name + ".sgraph.yaml";
        YamlAssetSerializer::saveShaderGraphFile(p, shaderGraphs_[activeGraphIdx_]);
    }

    ShaderGraph& graph = shaderGraphs_[activeGraphIdx_];

    if (ImGui::BeginPopup("UrpAddNodePopup")) {
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.24f, 1.0f), "Create Node (Unity URP Library - %zu Nodes)",
                           ShaderGraph::allUrpNodeCatalog().size());
        ImGui::InputTextWithHint("##NodeSearch", "Search URP nodes (Fresnel, Flipbook, Voronoi, Lerp...)",
                                 nodeSearchBuf_, sizeof(nodeSearchBuf_));
        ImGui::Separator();
        ImGui::BeginChild("UrpNodeCatalogScroll", ImVec2(340.0f, 290.0f));
        for (int cat = 0; cat <= static_cast<int>(ShaderNodeCategory::MasterStack); ++cat) {
            const auto catEnum = static_cast<ShaderNodeCategory>(cat);
            if (nodeSearchBuf_[0] != '\0' || ImGui::TreeNodeEx(shaderNodeCategoryName(catEnum), ImGuiTreeNodeFlags_DefaultOpen)) {
                for (const auto& entry : ShaderGraph::allUrpNodeCatalog()) {
                    if (entry.category != catEnum) continue;
                    if (nodeSearchBuf_[0] != '\0' &&
                        std::string(entry.displayName).find(nodeSearchBuf_) == std::string::npos) {
                        continue;
                    }
                    if (ImGui::Selectable(entry.displayName)) {
                        const std::uint32_t newId = graph.addNode(entry.type, 260.0f, 160.0f);
                        ImNodes::SetCurrentContext(shaderImNodesCtx_);
                        ImNodes::SetNodeGridSpacePos(static_cast<int>(newId), ImVec2(260.0f, 160.0f));
                        RefreshShaderPreview();
                        ImGui::CloseCurrentPopup();
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", entry.tooltip);
                }
                if (nodeSearchBuf_[0] == '\0') ImGui::TreePop();
            }
        }
        ImGui::EndChild();
        ImGui::EndPopup();
    }

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float blackboardW = 195.0f;
    const float previewW = 215.0f;
    const float canvasW = std::max(240.0f, avail.x - blackboardW - previewW - 16.0f);

    // Left Pane: Unity Shader Graph Blackboard + docked searchable Node Library
    ImGui::BeginChild("UrpBlackboardPane", ImVec2(blackboardW, avail.y), ImGuiChildFlags_Borders);
    ImGui::BeginTabBar("##GraphLeftTabs");
    const bool blackboardTabOpen = ImGui::BeginTabItem("Blackboard");
    ImGui::TextColored(ImVec4(0.58f, 0.88f, 1.0f, 1.0f), "Blackboard");
    ImGui::TextDisabled("%s", graph.name.c_str());
    if (ImGui::SmallButton("+ Color")) {
        const std::string idx = std::to_string(graph.blackboard.size() + 1u);
        graph.addBlackboardProperty({"Color " + idx, "_Color" + idx, ShaderPinType::Vec4, {0.3f, 0.85f, 1.0f, 1.0f}, 0.0f, 1.0f, {}, true});
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Float")) {
        const std::string idx = std::to_string(graph.blackboard.size() + 1u);
        graph.addBlackboardProperty({"Value " + idx, "_Val" + idx, ShaderPinType::Float, {0.5f, 0.0f, 0.0f, 1.0f}, 0.0f, 2.0f, {}, true});
    }
    ImGui::Separator();
    for (std::size_t bi = 0; bi < graph.blackboard.size(); ++bi) {
        auto& bp = graph.blackboard[bi];
        ImGui::PushID(static_cast<int>(bi));
        ImGui::Text("%s", bp.name.c_str());
        if (bp.type == ShaderPinType::Vec4) {
            float c3[3] = {bp.value.x, bp.value.y, bp.value.z};
            if (ImGui::ColorEdit3("##BBCol", c3, ImGuiColorEditFlags_NoInputs)) {
                bp.value = {c3[0], c3[1], c3[2], 1.0f};
                RefreshShaderPreview();
                RefreshViewportRender();
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%s", bp.referenceName.c_str());
        } else {
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::SliderFloat("##BBFlt", &bp.value.x, bp.minLimit, bp.maxLimit, "%.2f")) {
                RefreshShaderPreview();
                RefreshViewportRender();
            }
        }
        ImGui::PopID();
    }
    if (blackboardTabOpen) ImGui::EndTabItem();

    // Node Library tab: always-visible, searchable Unity-style "Create Node" palette.
    const bool libraryTabOpen = ImGui::BeginTabItem("Node Library");
    if (libraryTabOpen) {
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##LibSearch", "Search nodes...", nodeSearchBuf_, sizeof(nodeSearchBuf_));
    ImGui::TextDisabled("%zu URP nodes", ShaderGraph::allUrpNodeCatalog().size());
    ImGui::BeginChild("NodeLibraryScroll", ImVec2(0.0f, 0.0f));
    for (int cat = 0; cat <= static_cast<int>(ShaderNodeCategory::MasterStack); ++cat) {
        const auto catEnum = static_cast<ShaderNodeCategory>(cat);
        bool anyInCategory = false;
        for (const auto& entry : ShaderGraph::allUrpNodeCatalog()) {
            if (entry.category != catEnum) continue;
            if (nodeSearchBuf_[0] != '\0' && std::string(entry.displayName).find(nodeSearchBuf_) == std::string::npos) continue;
            anyInCategory = true;
            break;
        }
        if (!anyInCategory) continue;
        if (ImGui::TreeNodeEx(shaderNodeCategoryName(catEnum), ImGuiTreeNodeFlags_DefaultOpen)) {
            for (const auto& entry : ShaderGraph::allUrpNodeCatalog()) {
                if (entry.category != catEnum) continue;
                if (nodeSearchBuf_[0] != '\0' && std::string(entry.displayName).find(nodeSearchBuf_) == std::string::npos) continue;
                ImGui::PushID(static_cast<int>(entry.type));
                if (ImGui::Selectable(entry.displayName)) {
                    const float spawnX = 260.0f + static_cast<float>(graph.nodes().size() % 5u) * 22.0f;
                    const float spawnY = 150.0f + static_cast<float>(graph.nodes().size() % 7u) * 26.0f;
                    const std::uint32_t newId = graph.addNode(entry.type, spawnX, spawnY);
                    ImNodes::SetCurrentContext(shaderImNodesCtx_);
                    ImNodes::SetNodeGridSpacePos(static_cast<int>(newId), ImVec2(spawnX, spawnY));
                    RefreshShaderPreview();
                    RefreshViewportRender();
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", entry.tooltip);
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
    }
    ImGui::EndChild();
    ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
    ImGui::EndChild();

    ImGui::SameLine();

    // Center Pane: ImNodes Unity URP Node Graph Canvas
    ImNodes::SetCurrentContext(shaderImNodesCtx_);
    ImGui::BeginChild("ImNodesShaderCanvas", ImVec2(canvasW, avail.y), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar);
    ImNodes::BeginNodeEditor();

    const bool needInitialPos = (positionedShaderGraphIdx_ != activeGraphIdx_);
    for (ShaderNode& n : graph.nodesMut()) {
        if (needInitialPos) {
            ImNodes::SetNodeGridSpacePos(static_cast<int>(n.id), ImVec2(n.posX, n.posY));
        }
        ImU32 hdrCol = 0, hdrHov = 0;
        const char* hdrIcon = "";
        shaderNodeHeaderTheme(n.type, hdrCol, hdrHov, hdrIcon);
        ImNodes::PushColorStyle(ImNodesCol_TitleBar, hdrCol);
        ImNodes::PushColorStyle(ImNodesCol_TitleBarHovered, hdrHov);
        ImNodes::PushColorStyle(ImNodesCol_TitleBarSelected, IM_COL32(255, 140, 26, 255));

        ImNodes::BeginNode(static_cast<int>(n.id));
        ImNodes::BeginNodeTitleBar();
        ImGui::Text("%s%s", hdrIcon, n.title.c_str());
        ImNodes::EndNodeTitleBar();

        ImGui::Dummy(ImVec2(174.0f, 1.0f));

        if (n.type == ShaderNodeType::ColorConst || n.type == ShaderNodeType::ColorRamp) {
            float col3[3] = {n.param0.x, n.param0.y, n.param0.z};
            if (ImGui::ColorEdit3("##Col", col3, ImGuiColorEditFlags_NoInputs)) {
                n.param0.x = col3[0]; n.param0.y = col3[1]; n.param0.z = col3[2];
                RefreshShaderPreview();
                RefreshViewportRender();
            }
            ImGui::SameLine();
            ImGui::TextDisabled("Tint");
        } else if (n.type == ShaderNodeType::FloatConst || n.type == ShaderNodeType::VoronoiNoise ||
                   n.type == ShaderNodeType::FresnelEffect || n.type == ShaderNodeType::GradientNoise) {
            ImGui::SetNextItemWidth(145.0f);
            if (ImGui::SliderFloat("##Val", &n.param0.x, 0.1f, 16.0f, "%.2f")) {
                RefreshShaderPreview();
                RefreshViewportRender();
            }
        }

        for (const auto& inp : n.inputs) {
            ImNodes::PushColorStyle(ImNodesCol_Pin, pinTypeColor(inp.type));
            ImNodes::BeginInputAttribute(static_cast<int>(inp.id), ImNodesPinShape_CircleFilled);
            ImGui::TextColored(ImVec4(0.88f, 0.91f, 0.97f, 1.0f), "%s", inp.name.c_str());
            ImNodes::EndInputAttribute();
            ImNodes::PopColorStyle();
        }
        if (ShaderGraph::isMasterNodeType(n.type)) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.95f, 0.52f, 0.14f, 0.85f));
            const std::string addInputLabel = "+ Add Input##addin" + std::to_string(n.id);
            if (ImGui::SmallButton(addInputLabel.c_str())) {
                graph.addMasterInput(n.id, "Input " + std::to_string(n.inputs.size()),
                                     ShaderPinType::Vec3, {0.0f, 0.0f, 0.0f, 1.0f});
                RefreshShaderPreview();
            }
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Unity-style 'Add Input': grows this master stack with a new slot");
            }
        }
        for (const auto& outp : n.outputs) {
            ImNodes::PushColorStyle(ImNodesCol_Pin, pinTypeColor(outp.type));
            ImNodes::BeginOutputAttribute(static_cast<int>(outp.id), ImNodesPinShape_QuadFilled);
            const float textW = ImGui::CalcTextSize(outp.name.c_str()).x;
            const float indent = std::max(4.0f, 162.0f - textW);
            ImGui::Indent(indent);
            ImGui::TextColored(ImVec4(0.96f, 0.92f, 0.98f, 1.0f), "%s", outp.name.c_str());
            ImGui::Unindent(indent);
            ImNodes::EndOutputAttribute();
            ImNodes::PopColorStyle();
        }

        ImNodes::EndNode();
        ImNodes::PopColorStyle();
        ImNodes::PopColorStyle();
        ImNodes::PopColorStyle();

        const ImVec2 curGridPos = ImNodes::GetNodeGridSpacePos(static_cast<int>(n.id));
        n.posX = curGridPos.x;
        n.posY = curGridPos.y;
    }
    positionedShaderGraphIdx_ = activeGraphIdx_;

    for (const ShaderLink& l : graph.links()) {
        ImU32 linkCol = IM_COL32(112, 214, 250, 235);
        for (const auto& n : graph.nodes()) {
            if (n.id == l.fromNode) {
                for (const auto& op : n.outputs) {
                    if (op.id == l.fromPin) linkCol = pinTypeColor(op.type);
                }
            }
        }
        ImNodes::PushColorStyle(ImNodesCol_Link, linkCol);
        ImNodes::Link(static_cast<int>(l.id), static_cast<int>(l.fromPin), static_cast<int>(l.toPin));
        ImNodes::PopColorStyle();
    }

    ImNodes::MiniMap(0.16f, ImNodesMiniMapLocation_BottomRight);
    ImNodes::EndNodeEditor();

    int startAttr = 0, endAttr = 0;
    if (ImNodes::IsLinkCreated(&startAttr, &endAttr)) {
        std::uint32_t fn = 0u, fp = 0u, tn = 0u, tp = 0u;
        for (const auto& n : graph.nodes()) {
            for (std::size_t k = 0; k < n.outputs.size(); ++k) {
                if (static_cast<int>(n.outputs[k].id) == startAttr) { fn = n.id; fp = static_cast<std::uint32_t>(k); }
            }
            for (std::size_t k = 0; k < n.inputs.size(); ++k) {
                if (static_cast<int>(n.inputs[k].id) == endAttr) { tn = n.id; tp = static_cast<std::uint32_t>(k); }
            }
        }
        // Unity-parity retargeting: dropping onto an occupied input re-points that input instead of
        // silently leaving a stale duplicate link behind.
        const bool retargeted = (fn != 0u && tn != 0u) && graph.hasIncomingLink(tn, tp) &&
                                graph.retargetInput(tn, tp, fn, fp);
        if (retargeted || (fn != 0u && tn != 0u && graph.connect(fn, fp, tn, tp))) {
            RefreshShaderPreview();
            RefreshViewportRender();
        }
    }
    int destroyedLink = 0;
    if (ImNodes::IsLinkDestroyed(&destroyedLink)) {
        if (graph.removeLinkById(static_cast<std::uint32_t>(destroyedLink))) {
            RefreshShaderPreview();
            RefreshViewportRender();
        }
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // Right Pane: Main Preview Sphere + Generated Shader Source
    ImGui::BeginChild("ShaderPreviewPane", ImVec2(previewW, avail.y), ImGuiChildFlags_Borders);
    ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.24f, 1.0f), "Main Preview");
    if (shaderPreviewImage_ != nullptr) {
        const float padX = std::max(0.0f, (ImGui::GetContentRegionAvail().x - 148.0f) * 0.5f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + padX);
        ImGui::Image(shaderPreviewImage_->GetTextureID(), ImVec2(148.0f, 148.0f));
    }
    ImGui::Separator();
    ImGui::TextDisabled("Generated Shader Code:");
    ImGui::BeginChild("GlslCodeScroll", ImVec2(0.0f, 0.0f));
    ImGui::TextUnformatted(cachedGlslSource_.c_str());
    ImGui::EndChild();
    ImGui::EndChild();

    ImGui::End();
}

// ============================================================================
// 7. Dialogue Graph, Multi-Track Timeline Sequencer, Performance & Modals
// ============================================================================
void SakuraEditorLayer::DrawDialogueGraphPanel() {
    ImGui::Begin(ICON_PH_CHAT_CIRCLE_DOTS " Dialogue Graph");

    const ActiveDialogueView view = dialogueGraph_.currentView();
    if (ImGui::SmallButton(ICON_PH_PLAY " Restart")) {
        dialogueGraph_.startFromBeginning(&lua_);
        rmlSuite_.setScreen(GameUiScreen::DialogueVN);
        RefreshViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(ICON_PH_ARROW_RIGHT " Advance")) {
        dialogueGraph_.advance(&lua_);
        RefreshViewportRender();
    }
    if (view.waitingForChoice) {
        for (std::size_t c = 0u; c < view.availableChoices.size(); ++c) {
            ImGui::SameLine();
            if (ImGui::SmallButton(("Choice #" + std::to_string(c + 1u)).c_str())) {
                dialogueGraph_.selectChoice(c, &lua_);
                RefreshViewportRender();
            }
        }
    }

    ImNodes::SetCurrentContext(dialogueImNodesCtx_);
    ImNodes::BeginNodeEditor();
    for (DialogueNode& n : dialogueGraph_.nodesMut()) {
        if (!dialoguePositionsInitialized_) {
            ImNodes::SetNodeGridSpacePos(static_cast<int>(n.id), ImVec2(n.posX, n.posY));
        }
        const bool isActive = view.active && (view.currentNodeId == n.id);
        ImU32 hdrCol = 0, hdrHov = 0;
        const char* hdrIcon = "";
        dialogueNodeHeaderTheme(n.type, hdrCol, hdrHov, hdrIcon);
        ImNodes::PushColorStyle(ImNodesCol_TitleBar, hdrCol);
        ImNodes::PushColorStyle(ImNodesCol_TitleBarHovered, hdrHov);
        ImNodes::PushColorStyle(ImNodesCol_TitleBarSelected, hdrHov);
        ImNodes::BeginNode(static_cast<int>(n.id));
        ImNodes::BeginNodeTitleBar();
        ImGui::Text("%s%s%s", hdrIcon, n.title.c_str(), isActive ? " [ACTIVE]" : "");
        ImNodes::EndNodeTitleBar();
        ImGui::Dummy(ImVec2(198.0f, 1.0f));
        if (n.inPinId != 0u) {
            ImNodes::BeginInputAttribute(static_cast<int>(n.inPinId), ImNodesPinShape_CircleFilled);
            ImGui::TextDisabled("In");
            ImNodes::EndInputAttribute();
        }
        if (n.type == DialogueNodeType::Speech || n.type == DialogueNodeType::Choice) {
            ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.86f, 1.0f), "%s", n.speaker.c_str());
            ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + 195.0f);
            ImGui::TextWrapped("%s", n.text.c_str());
            ImGui::PopTextWrapPos();
        }
        if (n.type == DialogueNodeType::Choice) {
            for (const auto& ch : n.choices) {
                ImNodes::BeginOutputAttribute(static_cast<int>(ch.outPinId), ImNodesPinShape_TriangleFilled);
                ImGui::TextColored(ImVec4(1.0f, 0.88f, 0.56f, 1.0f), "> %s", ch.choiceText.c_str());
                ImNodes::EndOutputAttribute();
            }
        } else {
            for (std::uint32_t op : n.outPinIds) {
                ImNodes::BeginOutputAttribute(static_cast<int>(op), ImNodesPinShape_TriangleFilled);
                ImGui::Indent(136.0f);
                ImGui::TextDisabled("Next");
                ImGui::Unindent(136.0f);
                ImNodes::EndOutputAttribute();
            }
        }
        ImNodes::EndNode();
        ImNodes::PopColorStyle();
        ImNodes::PopColorStyle();
        ImNodes::PopColorStyle();
        const ImVec2 gp = ImNodes::GetNodeGridSpacePos(static_cast<int>(n.id));
        n.posX = gp.x;
        n.posY = gp.y;
    }
    dialoguePositionsInitialized_ = true;
    for (const DialogueLink& l : dialogueGraph_.links()) {
        ImNodes::Link(static_cast<int>(l.id), static_cast<int>(l.fromPinId), static_cast<int>(l.toPinId));
    }
    ImNodes::MiniMap(0.16f, ImNodesMiniMapLocation_BottomRight);
    ImNodes::EndNodeEditor();
    ImGui::End();
}

void SakuraEditorLayer::DrawTimelineAndAudioPanel() {
    ImGui::Begin(ICON_PH_FILM_STRIP " Timeline");

    if (ImGui::SmallButton(timelineSeq_.playing ? (ICON_PH_PAUSE " Pause") : (ICON_PH_PLAY " Play Sequence"))) {
        timelineSeq_.playing = !timelineSeq_.playing;
    }
    ImGui::SameLine();
    ImGui::Checkbox("Loop", &timelineSeq_.looping);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::SliderFloat("Playhead (s)", &timelineSeq_.playheadSeconds, 0.0f, timelineSeq_.durationSeconds, "%.2f s")) {
        const auto tf = timelineSeq_.scrubTo(timelineSeq_.playheadSeconds);
        if (tf.hasCameraOverride) {
            viewportSettings_.camera.position = tf.cameraPos;
            viewportSettings_.camera.target = tf.cameraTarget;
            RefreshViewportRender();
        }
    }

    // Visual Multi-Track Keyframe Clip Sequencer
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float w = std::max(260.0f, ImGui::GetContentRegionAvail().x);
    const float rowH = 22.0f;
    const float totalH = static_cast<float>(timelineSeq_.tracks.size()) * rowH + 8.0f;
    const float labelColW = 145.0f;
    const float trackW = w - labelColW - 10.0f;

    dl->AddRectFilled(p0, ImVec2(p0.x + w, p0.y + totalH), IM_COL32(18, 20, 27, 255), 5.0f);
    for (std::size_t ti = 0; ti < timelineSeq_.tracks.size(); ++ti) {
        const auto& tr = timelineSeq_.tracks[ti];
        const float y = p0.y + 4.0f + static_cast<float>(ti) * rowH;
        dl->AddText(ImVec2(p0.x + 8.0f, y + 3.0f), IM_COL32(204, 210, 226, 255), tr.name.c_str());
        for (const auto& c : tr.clips) {
            const float x0 = p0.x + labelColW + (c.startTime / timelineSeq_.durationSeconds) * trackW;
            const float x1 = p0.x + labelColW + ((c.startTime + c.duration) / timelineSeq_.durationSeconds) * trackW;
            const ImU32 clipCol = (ti == 0) ? IM_COL32(52, 128, 196, 210) :
                                  (ti == 1) ? IM_COL32(192, 74, 132, 210) :
                                  (ti == 2) ? IM_COL32(228, 126, 38, 210) :
                                              IM_COL32(62, 168, 132, 210);
            dl->AddRectFilled(ImVec2(x0, y + 2.0f), ImVec2(std::max(x0 + 6.0f, x1 - 2.0f), y + rowH - 2.0f), clipCol, 4.0f);
            dl->PushClipRect(ImVec2(x0, y), ImVec2(x1 - 2.0f, y + rowH), true);
            dl->AddText(ImVec2(x0 + 5.0f, y + 3.0f), IM_COL32_WHITE, c.label.c_str());
            dl->PopClipRect();
        }
    }
    const float phX = p0.x + labelColW + (timelineSeq_.playheadSeconds / timelineSeq_.durationSeconds) * trackW;
    dl->AddLine(ImVec2(phX, p0.y), ImVec2(phX, p0.y + totalH), IM_COL32(255, 148, 32, 255), 2.2f);
    ImGui::Dummy(ImVec2(w, totalH + 4.0f));
    ImGui::End();
}

void SakuraEditorLayer::DrawTracyProfilerPanel() {
    ImGui::Begin(ICON_PH_GAUGE " Profiler");
    auto& prof = SakuraFrameProfiler::instance();
    const auto snap = prof.latestCompletedFrame();
    std::size_t cursor = 0u;
    const auto hist = prof.frameTimeHistoryMs(cursor);
    ImGui::TextColored(ImVec4(0.48f, 0.94f, 0.78f, 1.0f),
                       "%.1f FPS (%.2f ms)  |  Physics Bodies: %u  |  Active VFX Particles: %zu",
                       prof.smoothedFps(), snap.totalFrameMs,
                       joltPhysics_.telemetry().totalBodies,
                       flipbookEmitters_.empty() ? 0u : flipbookEmitters_[0].activeParticleCount());
    float ordered[SakuraFrameProfiler::kHistoryFrames]{};
    for (std::size_t i = 0u; i < SakuraFrameProfiler::kHistoryFrames; ++i) {
        ordered[i] = hist[(cursor + i) % SakuraFrameProfiler::kHistoryFrames];
    }
    ImGui::PlotHistogram("##FrameHist", ordered, static_cast<int>(SakuraFrameProfiler::kHistoryFrames),
                         0, "Frame Time (ms)", 0.0f, 25.0f, ImVec2(-1.0f, 52.0f));
    ImGui::End();
}

void SakuraEditorLayer::DrawProjectAndNetworkPanel() {
    ImGui::Begin(ICON_PH_PACKAGE " Build");
    ImGui::Text("Project: %s v%s", projectSettings_.projectName.c_str(), projectSettings_.version.c_str());
    if (ImGui::Button(ICON_PH_PACKAGE " Export Platform Bundle (Defold)...", ImVec2(-1.0f, 0.0f))) {
        showProjectSettingsWindow_ = true;
    }
    if (ImGui::Button(ICON_PH_WARNING_DIAMOND " Crash Diagnostics & Send Email...", ImVec2(-1.0f, 0.0f))) {
        showCrashReporterWindow_ = true;
    }
    const auto& net = network_.telemetry();
    ImGui::TextDisabled("Local Multiplayer UDP :%u | Sent %u pkts | RTT %.2f ms",
                        net.port, net.packetsSent, net.rttMilliseconds);
    ImGui::End();
}

void SakuraEditorLayer::DrawGame1ArenaViewportPanel() {
    ImGui::Begin(ICON_PH_GAME_CONTROLLER " Game");
    if (!game1Initialized_) RefreshGame1ViewportRender();

    if (ImGui::SmallButton(ICON_PH_PLAY " Step Combat")) {
        for (int i = 0; i < 12; ++i) {
            game1Slice_.input().setButtonRaw(InputButton::KeyW, true);
            game1Slice_.input().setButtonRaw(InputButton::MouseLeft, (i == 0 || i == 6));
            game1Slice_.stepFrame(1.0f / 60.0f);
        }
        game1Slice_.input().setButtonRaw(InputButton::KeyW, false);
        game1Slice_.input().setButtonRaw(InputButton::MouseLeft, false);
        RefreshGame1ViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(ICON_PH_SWORD " Heavy Finisher")) {
        game1Slice_.input().setButtonRaw(InputButton::MouseRight, true);
        game1Slice_.stepFrame(1.0f / 60.0f);
        game1Slice_.input().setButtonRaw(InputButton::MouseRight, false);
        for (int i = 0; i < 12; ++i) game1Slice_.stepFrame(1.0f / 60.0f);
        RefreshGame1ViewportRender();
    }
    ImGui::SameLine();
    auto switchLang = [this](const char* lang) { SetGameLocalizationLanguage(lang); };
    // Single language dropdown (nine shipped tables) keeps the combat toolbar uncluttered.
    {
        std::string active = game1Slice_.localization().activeLanguage();
        for (char& ch : active) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        ImGui::SetNextItemWidth(74.0f);
        if (ImGui::BeginCombo("##GameLanguage", active.c_str())) {
            for (const std::string& lang : game1Slice_.localization().availableLanguages()) {
                std::string label = lang;
                for (char& ch : label) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                if (ImGui::Selectable(label.c_str(), game1Slice_.localization().activeLanguage() == lang)) {
                    switchLang(lang.c_str());
                }
            }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Localization language (9 tables shipped)");
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Hitboxes", &game1Slice_.drawHitboxHurtboxGizmos)) RefreshGame1ViewportRender();
    ImGui::SameLine();
    if (ImGui::Checkbox("AI Paths", &game1Slice_.drawEnemyNavPaths)) RefreshGame1ViewportRender();

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if (game1ViewportImage_ != nullptr && avail.x > 32.0f && avail.y > 32.0f) {
        const float aspect = static_cast<float>(game1ViewportImage_->GetWidth()) /
                             static_cast<float>(std::max(1u, game1ViewportImage_->GetHeight()));
        ImVec2 drawSz = avail;
        if (drawSz.x / drawSz.y > aspect) drawSz.x = drawSz.y * aspect;
        else drawSz.y = drawSz.x / aspect;
        ImGui::Image(game1ViewportImage_->GetDescriptorSet(), drawSz);
    }
    ImGui::End();
}

void SakuraEditorLayer::DrawGame1SystemsInspectorPanel() {
    ImGui::Begin(ICON_PH_ROBOT " Game Controls & AI");
    ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.24f, 1.0f), "Game Flow & Input Retargeting");

    int profIdx = static_cast<int>(inputRetargeter_.activeProfile);
    const char* kProfiles[6] = {
        "Keyboard & Mouse", "Xbox Controller", "PlayStation DualSense",
        "Nintendo Switch Pro", "One-Handed Accessibility", "Mobile Touch"};
    if (ImGui::Combo("Input Profile", &profIdx, kProfiles, 6)) {
        inputRetargeter_.activeProfile = static_cast<InputDeviceProfile>(profIdx);
        inputRetargeter_.applyProfileToInputSystem(game1Slice_.input());
    }
    ImGui::TextDisabled("Jump: %s | Attack: %s | Lock-On: %s",
                        inputRetargeter_.promptGlyphForAction("Jump").c_str(),
                        inputRetargeter_.promptGlyphForAction("LightAttack").c_str(),
                        inputRetargeter_.promptGlyphForAction("LockOn").c_str());

    ImGui::Separator();
    if (ImGui::SmallButton("Title Menu")) { game1Slice_.activatePath(RenderPathPhase::TitleMenuPath, false); RefreshGame1ViewportRender(); }
    ImGui::SameLine();
    if (ImGui::SmallButton("Arena Wave")) { game1Slice_.startNewArenaCampaign(true); RefreshGame1ViewportRender(); }
    ImGui::SameLine();
    if (ImGui::SmallButton("Victory Results")) { game1Slice_.activatePath(RenderPathPhase::VictoryResultPath, false); RefreshGame1ViewportRender(); }

    const auto& sc = game1Slice_.score();
    ImGui::Text("Wave %d/%d  |  Combo %dx  |  Burst %d%%  |  Score %d",
                sc.currentWave, sc.totalWaves, sc.currentComboHits, sc.burstGauge, sc.totalScore);

    // ---- Live Game #1 "Sakura Shrine Arena" vertical slice telemetry ----
    ImGui::SeparatorText("Game #1 Vertical Slice Inspector");

    ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.24f, 1.0f), "1. RenderPath & RmlUi Draw Stream");
    ImGui::BulletText("Active Phase: %s", renderPathPhaseName(game1Slice_.currentPhase()));
    ImGui::BulletText("CanvasScaler: virtual %ux%u  |  DPR %.2f  |  physical %ux%u",
                      game1Slice_.canvas().virtualWidth, game1Slice_.canvas().virtualHeight,
                      game1Slice_.canvas().effectiveDpRatio(),
                      game1Slice_.canvas().physicalWidth(), game1Slice_.canvas().physicalHeight());
    // Editor chrome is English-only (the ImGui atlas carries no CJK), so the localized
    // title is reported by size rather than echoed: the glyphs themselves render in RmlUi.
    {
        const std::string localizedTitle = game1Slice_.localization().get("ui.game_title");
        ImGui::BulletText("Localization: [%s] ui.game_title = %zu UTF-8 bytes (drawn by RmlUi, not ImGui)",
                          game1Slice_.localization().activeLanguage().c_str(), localizedTitle.size());
    }

    ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.24f, 1.0f), "2. Capsule Hitboxes & Spring Arm");
    ImGui::BulletText("Locked Enemy: %u  |  Combatants: %zu  |  Lock-On: %s",
                      game1Slice_.lockedEnemyEntity(), game1Slice_.combat().combatants().size(),
                      game1Slice_.springCamera().isLockOnActive() ? "ACTIVE" : "FREE");
    ImGui::BulletText("Spring Arm: arm %.2f m  |  pitch %.1f deg  |  yaw %.1f deg  |  %s",
                      game1Slice_.springCamera().currentArmLength(),
                      game1Slice_.springCamera().pitchRadians * 57.29578f,
                      game1Slice_.springCamera().yawRadians * 57.29578f,
                      game1Slice_.springCamera().wasClippedLastFrame() ? "WALL CLIPPED" : "CLEAR");

    ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.24f, 1.0f), "3. Prefabs, VoxelNavGrid & Enemy AI");
    ImGui::BulletText("VoxelNavGrid %dx%d  |  Blocked Cells: %zu",
                      game1Slice_.voxelNav().resX(), game1Slice_.voxelNav().resZ(),
                      game1Slice_.voxelNav().blockedCellCount());
    ImGui::BulletText("Spawned Prefab Instances: %zu", game1Slice_.spawnedInstances().size());
    for (const auto& inst : game1Slice_.spawnedInstances()) {
        ImGui::BulletText("  %s  ->  %s", inst.prefabName.c_str(), enemyAIStateName(inst.aiState));
    }
    if (ImGui::SmallButton("Save Arena State to YAML")) {
        PrefabRegistry::saveSceneInstancesYaml("assets/scenes/shrine_arena_wave1.yaml",
                                               "SakuraShrineArena_Wave1", game1Slice_.spawnedInstances());
        lua_.backlog().post(BackLogLevel::Info,
                            "Saved arena prefab state to assets/scenes/shrine_arena_wave1.yaml", simTime_);
    }

    ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.24f, 1.0f), "4. Living World NPCs & Witness Response");
    ImGui::BulletText("Citizens: %zu  |  Wanted: %d star(s)  |  Witness reports: %zu  |  Police: %s",
                      gtaNpcs_.npcs().size(), gtaNpcs_.wantedLevel(),
                      gtaNpcs_.witnessCount(),
                      gtaNpcs_.policeResponding() ? "RESPONDING" : "PATROL");
    if (gtaNpcs_.witnessCount() > 0u) {
        const auto& lastRep = gtaNpcs_.crimeReports().back();
        ImGui::BulletText("Last report: %s left a description ('%s')",
                          lastRep.witnessName.c_str(), lastRep.suspectDescription.c_str());
    }

    // CCTV cameras + alarm panels: crime sources that need no living witness.
    ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.65f, 1.0f), "4b. CCTV & Alarm Crime Sources");
    SurveillanceNetwork& cctv = gtaNpcs_.surveillance();
    ImGui::BulletText("Cameras: %zu online / %zu total  |  Alarms tripped: %u",
                      static_cast<std::size_t>(cctv.onlineCameraCount()), cctv.cameras().size(),
                      cctv.activeAlarmCount());
    for (const auto& cam : cctv.cameras()) {
        ImGui::PushID(static_cast<int>(cam.id));
        ImGui::BulletText("%s  [%s]  %.0fm  sightings %u", cam.label.c_str(),
                          cctvStateName(cam.state), static_cast<double>(cam.rangeMeters),
                          cam.sightings);
        ImGui::SameLine();
        if (ImGui::SmallButton(cam.state == CctvState::Offline ? "Restore" : "Disable")) {
            cctv.setCameraState(cam.id, cam.state == CctvState::Offline ? CctvState::Recording
                                                                       : CctvState::Offline);
        }
        ImGui::PopID();
    }
    for (const auto& panel : cctv.alarms()) {
        ImGui::BulletText("%s  [%s]  dispatch %d star(s)", panel.label.c_str(),
                          panel.triggered ? "SIREN" : (panel.armed ? "ARMED" : "DISARMED"),
                          panel.dispatchStars);
    }
    if (ImGui::SmallButton("File CCTV/alarm incident at the shrine gate")) {
        const std::uint32_t filed = gtaNpcs_.reportSurveilledCrime(Vec3{0.0f, 1.0f, 0.0f}, 0.9f);
        lua_.backlog().post(BackLogLevel::Warning,
                            "CCTV/alarm sources filed " + std::to_string(filed) +
                                " crime report(s); wanted " + std::to_string(gtaNpcs_.wantedLevel()),
                            simTime_);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Trip vault alarm")) {
        if (cctv.tripAlarmsNear(Vec3{2.4f, 0.0f, -3.0f}).empty()) {
            lua_.backlog().post(BackLogLevel::Info, "Vault alarm already sounding", simTime_);
        } else {
            lua_.backlog().post(BackLogLevel::Warning, "Vault alarm tripped: responders dispatched", simTime_);
        }
    }

    ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.24f, 1.0f), "5. EventBus Timeline");
    ImGui::TextDisabled("Total Published: %llu",
                        static_cast<unsigned long long>(game1Slice_.eventBus().totalPublishedCount()));
    const auto& hist = game1Slice_.eventBus().recentHistory();
    const std::size_t histStart = hist.size() > 6u ? hist.size() - 6u : 0u;
    for (std::size_t i = histStart; i < hist.size(); ++i) {
        ImGui::BulletText("[%s] %s", hist[i].name.c_str(), hist[i].payload.c_str());
    }
    ImGui::End();
}

// ============================================================================
// 8. Full Project Settings (incl. Defold Bundler & Localization),
//    Editor Preferences, and Crash Detection + Send Email Report Windows!
// ============================================================================
void SakuraEditorLayer::DrawModalsAndSettingsWindows() {
    if (showProjectSettingsWindow_) {
        ImGui::SetNextWindowSize(ImVec2(620.0f, 460.0f), ImGuiCond_FirstUseEver);
        if (ImGui::Begin(ICON_PH_GEAR " Project Settings & Defold Multi-Platform Export", &showProjectSettingsWindow_)) {
            if (ImGui::BeginTabBar("ProjSettingsTabs")) {
                if (ImGui::BeginTabItem("Defold Platform Bundler")) {
                    ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.24f, 1.0f),
                                       "Defold `Bob`-Style Cross-Platform Export + LiveUpdate Streaming");
                    int plat = static_cast<int>(defoldBundleCfg_.platform);
                    const char* kPlats[9] = {
                        "Windows (x86_64 .exe)", "Linux (x86_64)", "macOS (Universal2 .app)",
                        "Web HTML5 (WebGPU + WASM)", "Android (arm64 .apk)", "iOS (arm64 .ipa)",
                        "PlayStation 5 (submission)", "Xbox Series X|S (submission)",
                        "Switch 2 (submission)"};
                    ImGui::Combo("Target Platform", &plat, kPlats, 9);
                    defoldBundleCfg_.platform = static_cast<TargetBuildPlatform>(plat);
                    ImGui::Checkbox("Split LiveUpdate Streaming Archive (.livepak)", &defoldBundleCfg_.enableLiveUpdateSplitArchive);
                    ImGui::Checkbox("Strip Debug Symbols", &defoldBundleCfg_.stripDebugSymbols);
                    if (ImGui::Button(ICON_PH_PACKAGE " Build Platform Bundle Now", ImVec2(-1.0f, 32.0f))) {
                        lastDefoldReport_ = DefoldPlatformBundler::buildPlatformBundle(defoldBundleCfg_, "build/bundles");
                    }
                    if (!lastDefoldReport_.summaryLog.empty()) {
                        ImGui::TextWrapped("%s", lastDefoldReport_.summaryLog.c_str());
                    }
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Input & Retargeting")) {
                    ImGui::Checkbox("Swap Confirm / Cancel Buttons (Switch/JP Layout)", &inputRetargeter_.swapConfirmCancel);
                    ImGui::Checkbox("Invert Camera Vertical Look", &inputRetargeter_.invertLookY);
                    ImGui::SliderFloat("Stick Response Curve", &inputRetargeter_.stickResponseExponent, 1.0f, 2.2f);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Localization")) {
                    ImGui::Text("Supported Languages (9 tables): en, ja, zh, ko, es, fr, de, it, pt");
                    for (const auto& code : game1Slice_.localization().availableLanguages()) {
                        if (ImGui::SmallButton(code.c_str())) {
                            game1Slice_.localization().setActiveLanguage(code);
                            RmlUiSystem::setUnicodeLanguageHint(code);
                        }
                        ImGui::SameLine();
                    }
                    ImGui::NewLine();
                    ImGui::Text("Sample 'ui.game_title': %s", game1Slice_.localization().get("ui.game_title").c_str());
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Quality & Rendering")) {
                    if (ImGui::Checkbox("Sun Shadows", &enable4CascadeCSM_)) RefreshViewportRender();
                    if (ImGui::Checkbox("Indirect Bounce Lighting", &enableDDGIBounce_)) RefreshViewportRender();
                    if (ImGui::Checkbox("Floor Mirror Reflections", &viewportSettings_.enableHybridRayTracing)) RefreshViewportRender();
                    if (ImGui::Checkbox("Painterly Sky Filter", &viewportSettings_.advancedAnime.kuwaharaBackground)) RefreshViewportRender();
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
        }
        ImGui::End();
    }

    if (showPreferencesWindow_) {
        ImGui::SetNextWindowSize(ImVec2(520.0f, 360.0f), ImGuiCond_FirstUseEver);
        if (ImGui::Begin(ICON_PH_WRENCH " Editor Preferences", &showPreferencesWindow_)) {
            const char* kThemes[3] = {"Sakura Minimal Slate (Default)", "Unity Pro Charcoal", "Clean Daylight"};
            if (ImGui::Combo("Editor Theme", &editorPrefs_.uiThemeIndex, kThemes, 3)) {
                ApplyMinimalStudioTheme(editorPrefs_.uiThemeIndex);
            }
            int ide = static_cast<int>(editorPrefs_.externalIde);
            const char* kIdes[6] = {
                "Visual Studio Code (code -g)", "Cursor (cursor -g)", "JetBrains CLion",
                "Neovim Terminal", "Sublime Text", "Custom Command"};
            if (ImGui::Combo("External Script IDE", &ide, kIdes, 6)) {
                editorPrefs_.externalIde = static_cast<ExternalIdeKind>(ide);
            }
            if (editorPrefs_.externalIde == ExternalIdeKind::CustomCommand) {
                char cmdBuf[192]{};
                std::snprintf(cmdBuf, sizeof(cmdBuf), "%s", editorPrefs_.customIdeCommand.c_str());
                if (ImGui::InputText("Custom IDE Command", cmdBuf, sizeof(cmdBuf))) {
                    editorPrefs_.customIdeCommand = cmdBuf;
                }
            }
            float outCol[3] = {editorPrefs_.selectionOutlineColor.x, editorPrefs_.selectionOutlineColor.y, editorPrefs_.selectionOutlineColor.z};
            if (ImGui::ColorEdit3("Selection Outline Color", outCol)) {
                editorPrefs_.selectionOutlineColor = {outCol[0], outCol[1], outCol[2], 1.0f};
                RefreshViewportRender();
            }
            if (ImGui::SliderFloat("Outline Thickness (px)", &editorPrefs_.selectionOutlineThickness, 1.0f, 4.0f, "%.1f")) {
                RefreshViewportRender();
            }
            ImGui::Checkbox("Clear Console on Play", &editorPrefs_.clearConsoleOnPlay);
            ImGui::Checkbox("Collapse Duplicate Console Logs", &editorPrefs_.collapseDuplicateLogs);
            if (ImGui::Button("Save Preferences")) {
                editorPrefs_.saveYaml("assets/editor_preferences.yaml");
            }
        }
        ImGui::End();
    }

    if (showCrashReporterWindow_) {
        ImGui::SetNextWindowSize(ImVec2(580.0f, 380.0f), ImGuiCond_FirstUseEver);
        if (ImGui::Begin(ICON_PH_WARNING " Crash Diagnostics & Email Crash Reporter", &showCrashReporterWindow_)) {
            ImGui::TextColored(ImVec4(1.0f, 0.56f, 0.34f, 1.0f),
                               "POSIX Signal Guard + Watchdog + Diagnostic Email Dispatcher");
            ImGui::InputText("Support Email", crashEmailBuf_, sizeof(crashEmailBuf_));
            ImGui::InputText("User Notes", crashNotesBuf_, sizeof(crashNotesBuf_));
            if (ImGui::Button("Capture Diagnostic Snapshot & Send Report to Email", ImVec2(-1.0f, 32.0f))) {
                const auto rep = crashReporter_.captureReport("User-Triggered Diagnostic Report");
                lastCrashEmailResult_ = crashReporter_.sendCrashReportEmail(rep, crashEmailBuf_, crashNotesBuf_, false);
            }
            if (!lastCrashEmailResult_.statusMessage.empty()) {
                ImGui::Separator();
                ImGui::TextWrapped("%s", lastCrashEmailResult_.statusMessage.c_str());
                ImGui::TextDisabled("mailto URI ready: %.72s...", lastCrashEmailResult_.mailtoUri.c_str());
            }
        }
        ImGui::End();
    }
}

} // namespace sakura::editor
