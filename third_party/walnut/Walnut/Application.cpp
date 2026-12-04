#include "Application.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "ImGui/Roboto-Regular.embed"
#include "sakura/renderer/SoftwareRenderer.hpp"

namespace Walnut {

namespace {
Application* s_Instance = nullptr;

inline void unpackImColor(ImU32 col, float& r, float& g, float& b, float& a) noexcept {
    r = static_cast<float>((col >> IM_COL32_R_SHIFT) & 0xFFu) * (1.0f / 255.0f);
    g = static_cast<float>((col >> IM_COL32_G_SHIFT) & 0xFFu) * (1.0f / 255.0f);
    b = static_cast<float>((col >> IM_COL32_B_SHIFT) & 0xFFu) * (1.0f / 255.0f);
    a = static_cast<float>((col >> IM_COL32_A_SHIFT) & 0xFFu) * (1.0f / 255.0f);
}

inline void sampleSoftwareTexture(const SoftwareTexture* tex, float u, float v,
                                  float& tr, float& tg, float& tb, float& ta) noexcept {
    if (tex == nullptr || tex->width == 0 || tex->height == 0 || tex->rgba.empty()) {
        tr = tg = tb = ta = 1.0f;
        return;
    }
    const float uc = std::clamp(u, 0.0f, 1.0f) * static_cast<float>(tex->width) - 0.5f;
    const float vc = std::clamp(v, 0.0f, 1.0f) * static_cast<float>(tex->height) - 0.5f;
    const int x0 = std::clamp(static_cast<int>(std::floor(uc)), 0, static_cast<int>(tex->width) - 1);
    const int y0 = std::clamp(static_cast<int>(std::floor(vc)), 0, static_cast<int>(tex->height) - 1);
    const int x1 = std::min(x0 + 1, static_cast<int>(tex->width) - 1);
    const int y1 = std::min(y0 + 1, static_cast<int>(tex->height) - 1);
    const float fx = std::clamp(uc - std::floor(uc), 0.0f, 1.0f);
    const float fy = std::clamp(vc - std::floor(vc), 0.0f, 1.0f);

    auto fetch = [&](int x, int y, float& r, float& g, float& b, float& a) noexcept {
        const size_t idx = (static_cast<size_t>(y) * tex->width + static_cast<size_t>(x)) * 4u;
        r = static_cast<float>(tex->rgba[idx + 0]) * (1.0f / 255.0f);
        g = static_cast<float>(tex->rgba[idx + 1]) * (1.0f / 255.0f);
        b = static_cast<float>(tex->rgba[idx + 2]) * (1.0f / 255.0f);
        a = static_cast<float>(tex->rgba[idx + 3]) * (1.0f / 255.0f);
    };

    float r00, g00, b00, a00;
    float r10, g10, b10, a10;
    float r01, g01, b01, a01;
    float r11, g11, b11, a11;
    fetch(x0, y0, r00, g00, b00, a00);
    fetch(x1, y0, r10, g10, b10, a10);
    fetch(x0, y1, r01, g01, b01, a01);
    fetch(x1, y1, r11, g11, b11, a11);

    const float w00 = (1.0f - fx) * (1.0f - fy);
    const float w10 = fx * (1.0f - fy);
    const float w01 = (1.0f - fx) * fy;
    const float w11 = fx * fy;
    tr = r00 * w00 + r10 * w10 + r01 * w01 + r11 * w11;
    tg = g00 * w00 + g10 * w10 + g01 * w01 + g11 * w11;
    tb = b00 * w00 + b10 * w10 + b01 * w01 + b11 * w11;
    ta = a00 * w00 + a10 * w10 + a01 * w01 + a11 * w11;
}

} // namespace

Application::Application(const ApplicationSpecification& applicationSpecification)
    : m_Specification(applicationSpecification) {
    s_Instance = this;
    Init();
}

Application::~Application() {
    Shutdown();
    if (s_Instance == this) {
        s_Instance = nullptr;
    }
}

Application& Application::Get() {
    return *s_Instance;
}

void Application::ApplySakuraWalnutDarkTheme() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 5.0f;
    style.ChildRounding = 4.0f;
    style.FrameRounding = 4.0f;
    style.PopupRounding = 5.0f;
    style.ScrollbarRounding = 6.0f;
    style.GrabRounding = 4.0f;
    style.TabRounding = 4.0f;
    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;
    style.FramePadding = ImVec2(7.0f, 4.0f);
    style.ItemSpacing = ImVec2(7.0f, 5.0f);

    auto& colors = style.Colors;
    colors[ImGuiCol_WindowBg]             = ImVec4(0.105f, 0.112f, 0.148f, 1.00f);
    colors[ImGuiCol_ChildBg]              = ImVec4(0.088f, 0.094f, 0.125f, 1.00f);
    colors[ImGuiCol_PopupBg]              = ImVec4(0.120f, 0.128f, 0.170f, 0.98f);
    colors[ImGuiCol_Border]               = ImVec4(0.215f, 0.230f, 0.305f, 0.85f);
    colors[ImGuiCol_FrameBg]              = ImVec4(0.155f, 0.166f, 0.220f, 1.00f);
    colors[ImGuiCol_FrameBgHovered]       = ImVec4(0.225f, 0.240f, 0.320f, 1.00f);
    colors[ImGuiCol_FrameBgActive]        = ImVec4(0.280f, 0.220f, 0.340f, 1.00f);
    colors[ImGuiCol_TitleBg]              = ImVec4(0.078f, 0.082f, 0.112f, 1.00f);
    colors[ImGuiCol_TitleBgActive]        = ImVec4(0.130f, 0.120f, 0.185f, 1.00f);
    colors[ImGuiCol_TitleBgCollapsed]     = ImVec4(0.078f, 0.082f, 0.112f, 0.85f);
    colors[ImGuiCol_MenuBarBg]            = ImVec4(0.085f, 0.090f, 0.122f, 1.00f);
    colors[ImGuiCol_Header]               = ImVec4(0.225f, 0.175f, 0.285f, 0.88f);
    colors[ImGuiCol_HeaderHovered]        = ImVec4(0.720f, 0.280f, 0.480f, 0.78f);
    colors[ImGuiCol_HeaderActive]         = ImVec4(0.860f, 0.330f, 0.540f, 1.00f);
    colors[ImGuiCol_Button]               = ImVec4(0.215f, 0.225f, 0.305f, 1.00f);
    colors[ImGuiCol_ButtonHovered]        = ImVec4(0.760f, 0.295f, 0.495f, 0.92f);
    colors[ImGuiCol_ButtonActive]         = ImVec4(0.900f, 0.360f, 0.570f, 1.00f);
    colors[ImGuiCol_CheckMark]            = ImVec4(0.950f, 0.460f, 0.680f, 1.00f);
    colors[ImGuiCol_SliderGrab]           = ImVec4(0.860f, 0.360f, 0.580f, 0.92f);
    colors[ImGuiCol_SliderGrabActive]     = ImVec4(0.960f, 0.480f, 0.700f, 1.00f);
    colors[ImGuiCol_Tab]                  = ImVec4(0.130f, 0.138f, 0.185f, 1.00f);
    colors[ImGuiCol_TabHovered]           = ImVec4(0.740f, 0.295f, 0.495f, 0.88f);
    colors[ImGuiCol_TabSelected]          = ImVec4(0.560f, 0.220f, 0.390f, 1.00f);
    colors[ImGuiCol_TabSelectedOverline]  = ImVec4(0.950f, 0.450f, 0.680f, 1.00f);
    colors[ImGuiCol_TabDimmed]            = ImVec4(0.100f, 0.106f, 0.142f, 1.00f);
    colors[ImGuiCol_TabDimmedSelected]    = ImVec4(0.235f, 0.185f, 0.290f, 1.00f);
    colors[ImGuiCol_DockingPreview]       = ImVec4(0.880f, 0.360f, 0.580f, 0.70f);
    colors[ImGuiCol_Separator]            = ImVec4(0.220f, 0.235f, 0.310f, 1.00f);
    colors[ImGuiCol_PlotHistogram]        = ImVec4(0.900f, 0.390f, 0.600f, 1.00f);
    colors[ImGuiCol_PlotLines]            = ImVec4(0.420f, 0.820f, 0.960f, 1.00f);
}

void Application::Init() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(static_cast<float>(m_Specification.Width),
                            static_cast<float>(m_Specification.Height));
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);

    ApplySakuraWalnutDarkTheme();

    ImFontConfig fontConfig;
    fontConfig.FontDataOwnedByAtlas = false;
    fontConfig.OversampleH = 2;
    fontConfig.OversampleV = 2;
    ImFont* robotoFont = io.Fonts->AddFontFromMemoryTTF(
        const_cast<uint8_t*>(g_RobotoRegular),
        static_cast<int>(sizeof(g_RobotoRegular)),
        15.5f,
        &fontConfig);
    {
        static const ImWchar kPhosphorRanges[] = {0xE000, 0xEEFF, 0};
        const char* kCandidatePaths[] = {
            "assets/fonts/Phosphor.ttf",
            "../assets/fonts/Phosphor.ttf",
            "/home/user/SakuraEngine/assets/fonts/Phosphor.ttf",
        };
        for (const char* candidate : kCandidatePaths) {
            FILE* fp = std::fopen(candidate, "rb");
            if (fp != nullptr) {
                std::fclose(fp);
                ImFontConfig iconCfg{};
                iconCfg.MergeMode = true;
                iconCfg.PixelSnapH = true;
                iconCfg.OversampleH = 2;
                iconCfg.OversampleV = 2;
                iconCfg.GlyphMinAdvanceX = 15.5f;
                iconCfg.GlyphOffset = ImVec2(0.0f, 2.5f);
                io.Fonts->AddFontFromFileTTF(candidate, 15.5f, &iconCfg, kPhosphorRanges);
                break;
            }
        }
    }
    if (robotoFont != nullptr) {
        io.FontDefault = robotoFont;
    }

    m_FramebufferRGBA.assign(
        static_cast<size_t>(m_Specification.Width) * static_cast<size_t>(m_Specification.Height) * 4u, 0u);
}

void Application::Shutdown() {
    for (auto& layer : m_LayerStack) {
        layer->OnDetach();
    }
    m_LayerStack.clear();
    m_ManagedAtlasTextures.clear();
    if (ImGui::GetCurrentContext() != nullptr) {
        ImGui::DestroyContext();
    }
}

void Application::StepOneFrame(float dt) {
    m_FrameTime = dt;
    m_TimeStep = std::min(dt, 0.0333f);
    m_ElapsedTime += dt;

    for (auto& layer : m_LayerStack) {
        layer->OnUpdate(m_TimeStep);
    }

    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(m_Specification.Width),
                            static_cast<float>(m_Specification.Height));
    io.DeltaTime = std::max(dt, 1.0e-4f);

    ImGui::NewFrame();

    // Walnut Root Fullscreen DockSpace + Menubar
    ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoDocking;
    if (m_MenubarCallback) {
        windowFlags |= ImGuiWindowFlags_MenuBar;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowViewport(viewport->ID);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    windowFlags |= ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                   ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;

    ImGui::Begin("WalnutDockSpaceHost", nullptr, windowFlags);
    ImGui::PopStyleVar(3);

    if (io.ConfigFlags & ImGuiConfigFlags_DockingEnable) {
        const ImGuiID dockspaceId = ImGui::GetID("VulkanAppDockspace");
        ImGui::DockSpace(dockspaceId, ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_None);
    }

    if (m_MenubarCallback) {
        if (ImGui::BeginMenuBar()) {
            m_MenubarCallback();
            ImGui::EndMenuBar();
        }
    }

    for (auto& layer : m_LayerStack) {
        layer->OnUIRender();
    }

    ImGui::End();

    ImGui::Render();
    ImDrawData* drawData = ImGui::GetDrawData();
    if (drawData != nullptr && drawData->DisplaySize.x > 0.0f && drawData->DisplaySize.y > 0.0f) {
        RenderDrawDataSoftware(drawData);
    }
}

void Application::Run() {
    m_Running = true;
    const uint32_t targetFrames = (m_Specification.HeadlessFrames > 0) ? m_Specification.HeadlessFrames : 4u;
    for (uint32_t f = 0; f < targetFrames && m_Running; ++f) {
        StepOneFrame(1.0f / 60.0f);
    }
    if (!m_Specification.CaptureOutputPath.empty()) {
        SaveFramebufferPNG(m_Specification.CaptureOutputPath);
    }
    m_Running = false;
}

void Application::Close() {
    m_Running = false;
}

bool Application::SaveFramebufferPNG(const std::string& path) const {
    sakura::renderer::ImageRGBA8 img;
    img.width = m_Specification.Width;
    img.height = m_Specification.Height;
    img.pixels = m_FramebufferRGBA;
    return sakura::renderer::SoftwareRenderer::savePng(path, img);
}

void Application::RenderDrawDataSoftware(ImDrawData* drawData) {
    const int fbW = static_cast<int>(m_Specification.Width);
    const int fbH = static_cast<int>(m_Specification.Height);
    if (fbW <= 0 || fbH <= 0) {
        return;
    }

    // 1. Honor ImGui 1.93 texture creation / update requests (e.g. Roboto TTF font atlas)
    if (drawData->Textures != nullptr) {
        for (ImTextureData* tex : *drawData->Textures) {
            if (tex == nullptr || tex->Status == ImTextureStatus_OK) {
                continue;
            }
            if (tex->Status == ImTextureStatus_WantCreate || tex->Status == ImTextureStatus_WantUpdates) {
                SoftwareTexture* sw = reinterpret_cast<SoftwareTexture*>(static_cast<uintptr_t>(tex->GetTexID()));
                if (sw == nullptr) {
                    auto owned = std::make_unique<SoftwareTexture>();
                    sw = owned.get();
                    m_ManagedAtlasTextures.push_back(std::move(owned));
                }
                sw->width = static_cast<uint32_t>(tex->Width);
                sw->height = static_cast<uint32_t>(tex->Height);
                sw->rgba.resize(static_cast<size_t>(sw->width) * static_cast<size_t>(sw->height) * 4u);
                if (tex->Format == ImTextureFormat_RGBA32 && tex->Pixels != nullptr) {
                    std::memcpy(sw->rgba.data(), tex->Pixels, sw->rgba.size());
                } else if (tex->Format == ImTextureFormat_Alpha8 && tex->Pixels != nullptr) {
                    const size_t n = static_cast<size_t>(sw->width) * static_cast<size_t>(sw->height);
                    for (size_t i = 0; i < n; ++i) {
                        sw->rgba[i * 4u + 0] = 255u;
                        sw->rgba[i * 4u + 1] = 255u;
                        sw->rgba[i * 4u + 2] = 255u;
                        sw->rgba[i * 4u + 3] = tex->Pixels[i];
                    }
                }
                tex->SetTexID(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(sw)));
                tex->SetStatus(ImTextureStatus_OK);
            } else if (tex->Status == ImTextureStatus_WantDestroy) {
                tex->SetTexID(ImTextureID_Invalid);
                tex->SetStatus(ImTextureStatus_Destroyed);
            }
        }
    }

    // 2. Clear background (#12131A)
    m_FramebufferRGBA.resize(static_cast<size_t>(fbW) * static_cast<size_t>(fbH) * 4u);
    for (size_t i = 0; i < m_FramebufferRGBA.size(); i += 4u) {
        m_FramebufferRGBA[i + 0] = 18u;
        m_FramebufferRGBA[i + 1] = 19u;
        m_FramebufferRGBA[i + 2] = 26u;
        m_FramebufferRGBA[i + 3] = 255u;
    }

    const ImVec2 clipOff = drawData->DisplayPos;
    const ImVec2 clipScale = drawData->FramebufferScale;

    // 3. Rasterize every command list
    for (int n = 0; n < drawData->CmdListsCount; ++n) {
        const ImDrawList* cmdList = drawData->CmdLists[n];
        const ImDrawVert* vtxBuf = cmdList->VtxBuffer.Data;
        const ImDrawIdx* idxBuf = cmdList->IdxBuffer.Data;

        for (int cmdIdx = 0; cmdIdx < cmdList->CmdBuffer.Size; ++cmdIdx) {
            const ImDrawCmd& pcmd = cmdList->CmdBuffer[cmdIdx];
            if (pcmd.UserCallback != nullptr) {
                if (pcmd.UserCallback != ImDrawCallback_ResetRenderState) {
                    pcmd.UserCallback(cmdList, &pcmd);
                }
                continue;
            }

            const int clipMinX = std::max(0, static_cast<int>(std::floor((pcmd.ClipRect.x - clipOff.x) * clipScale.x)));
            const int clipMinY = std::max(0, static_cast<int>(std::floor((pcmd.ClipRect.y - clipOff.y) * clipScale.y)));
            const int clipMaxX = std::min(fbW, static_cast<int>(std::ceil((pcmd.ClipRect.z - clipOff.x) * clipScale.x)));
            const int clipMaxY = std::min(fbH, static_cast<int>(std::ceil((pcmd.ClipRect.w - clipOff.y) * clipScale.y)));
            if (clipMaxX <= clipMinX || clipMaxY <= clipMinY) {
                continue;
            }

            const auto* swTex = reinterpret_cast<const SoftwareTexture*>(static_cast<uintptr_t>(pcmd.GetTexID()));
            const ImDrawIdx* idxPtr = idxBuf + pcmd.IdxOffset;
            const ImDrawVert* vtxBase = vtxBuf + pcmd.VtxOffset;

            for (unsigned int elem = 0; elem + 2 < pcmd.ElemCount; elem += 3u) {
                const ImDrawVert& v0 = vtxBase[idxPtr[elem + 0]];
                const ImDrawVert& v1 = vtxBase[idxPtr[elem + 1]];
                const ImDrawVert& v2 = vtxBase[idxPtr[elem + 2]];

                const float x0 = (v0.pos.x - clipOff.x) * clipScale.x;
                const float y0 = (v0.pos.y - clipOff.y) * clipScale.y;
                const float x1 = (v1.pos.x - clipOff.x) * clipScale.x;
                const float y1 = (v1.pos.y - clipOff.y) * clipScale.y;
                const float x2 = (v2.pos.x - clipOff.x) * clipScale.x;
                const float y2 = (v2.pos.y - clipOff.y) * clipScale.y;

                const float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
                if (std::abs(area) < 1.0e-5f) {
                    continue;
                }
                const float invArea = 1.0f / area;

                const int minX = std::max(clipMinX, static_cast<int>(std::floor(std::min({x0, x1, x2}))));
                const int maxX = std::min(clipMaxX - 1, static_cast<int>(std::ceil(std::max({x0, x1, x2}))));
                const int minY = std::max(clipMinY, static_cast<int>(std::floor(std::min({y0, y1, y2}))));
                const int maxY = std::min(clipMaxY - 1, static_cast<int>(std::ceil(std::max({y0, y1, y2}))));
                if (minX > maxX || minY > maxY) {
                    continue;
                }

                float r0, g0, b0, a0;
                float r1, g1, b1, a1;
                float r2, g2, b2, a2;
                unpackImColor(v0.col, r0, g0, b0, a0);
                unpackImColor(v1.col, r1, g1, b1, a1);
                unpackImColor(v2.col, r2, g2, b2, a2);

                const bool solidWhiteUv =
                    (std::abs(v0.uv.x - v1.uv.x) < 1.0e-6f && std::abs(v0.uv.x - v2.uv.x) < 1.0e-6f &&
                     std::abs(v0.uv.y - v1.uv.y) < 1.0e-6f && std::abs(v0.uv.y - v2.uv.y) < 1.0e-6f);
                float constTr = 1.0f, constTg = 1.0f, constTb = 1.0f, constTa = 1.0f;
                if (solidWhiteUv && swTex != nullptr) {
                    sampleSoftwareTexture(swTex, v0.uv.x, v0.uv.y, constTr, constTg, constTb, constTa);
                }

                for (int py = minY; py <= maxY; ++py) {
                    const float fy = static_cast<float>(py) + 0.5f;
                    for (int px = minX; px <= maxX; ++px) {
                        const float fx = static_cast<float>(px) + 0.5f;
                        const float w0 = ((x1 - fx) * (y2 - fy) - (y1 - fy) * (x2 - fx)) * invArea;
                        const float w1 = ((x2 - fx) * (y0 - fy) - (y2 - fy) * (x0 - fx)) * invArea;
                        const float w2 = 1.0f - w0 - w1;
                        if (w0 < -1.0e-4f || w1 < -1.0e-4f || w2 < -1.0e-4f) {
                            continue;
                        }

                        float tr = constTr, tg = constTg, tb = constTb, ta = constTa;
                        if (!solidWhiteUv && swTex != nullptr) {
                            const float u = w0 * v0.uv.x + w1 * v1.uv.x + w2 * v2.uv.x;
                            const float v = w0 * v0.uv.y + w1 * v1.uv.y + w2 * v2.uv.y;
                            sampleSoftwareTexture(swTex, u, v, tr, tg, tb, ta);
                        }

                        const float sr = (w0 * r0 + w1 * r1 + w2 * r2) * tr;
                        const float sg = (w0 * g0 + w1 * g1 + w2 * g2) * tg;
                        const float sb = (w0 * b0 + w1 * b1 + w2 * b2) * tb;
                        const float sa = std::clamp((w0 * a0 + w1 * a1 + w2 * a2) * ta, 0.0f, 1.0f);
                        if (sa <= 1.0e-4f) {
                            continue;
                        }

                        const size_t dstIdx = (static_cast<size_t>(py) * static_cast<size_t>(fbW) + static_cast<size_t>(px)) * 4u;
                        const float invA = 1.0f - sa;
                        const float dr = static_cast<float>(m_FramebufferRGBA[dstIdx + 0]) * (1.0f / 255.0f);
                        const float dg = static_cast<float>(m_FramebufferRGBA[dstIdx + 1]) * (1.0f / 255.0f);
                        const float db = static_cast<float>(m_FramebufferRGBA[dstIdx + 2]) * (1.0f / 255.0f);

                        m_FramebufferRGBA[dstIdx + 0] = static_cast<uint8_t>(std::clamp((sr * sa + dr * invA) * 255.0f, 0.0f, 255.0f));
                        m_FramebufferRGBA[dstIdx + 1] = static_cast<uint8_t>(std::clamp((sg * sa + dg * invA) * 255.0f, 0.0f, 255.0f));
                        m_FramebufferRGBA[dstIdx + 2] = static_cast<uint8_t>(std::clamp((sb * sa + db * invA) * 255.0f, 0.0f, 255.0f));
                        m_FramebufferRGBA[dstIdx + 3] = 255u;
                    }
                }
            }
        }
    }
}

} // namespace Walnut
