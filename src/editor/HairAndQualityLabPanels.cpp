// ============================================================================
// v0.9.0 -- "Hair Cards & Jiggle Bones" lab + "Adaptive Quality" governor panels.
//
// Left panel: a live CPU-rasterised portrait that proves the mobile-class hair
// recipe -- alpha-clipped cards, dual-lobe anisotropic highlight and a 2-4 bone
// spring chain (no strand simulation anywhere in this file).
// Right panel: the thermal/perf governor ladder with its transition log, so the
// degrade-fast / recover-slow policy can be watched instead of guessed at.
// ============================================================================
#include "sakura/editor/SakuraWalnutEditor.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sakura::editor {

namespace {

constexpr std::uint32_t kHairLabW = 860u;
constexpr std::uint32_t kHairLabH = 620u;

// Orthographic "portrait" framing in metres, shared by the face and the hair cards.
constexpr float kWorldH = 0.62f;
constexpr float kWorldCenterY = 0.03f;
constexpr float kWorldW = kWorldH * static_cast<float>(kHairLabW) / static_cast<float>(kHairLabH);

inline void putPixel(renderer::ImageRGBA8& img, int x, int y, const Vec3& rgb) {
    if (x < 0 || y < 0 || x >= static_cast<int>(img.width) || y >= static_cast<int>(img.height)) return;
    const std::size_t idx = (static_cast<std::size_t>(y) * img.width + static_cast<std::size_t>(x)) * 4u;
    img.pixels[idx + 0u] = static_cast<std::uint8_t>(clamp(saturate(rgb.x) * 255.0f, 0.0f, 255.0f));
    img.pixels[idx + 1u] = static_cast<std::uint8_t>(clamp(saturate(rgb.y) * 255.0f, 0.0f, 255.0f));
    img.pixels[idx + 2u] = static_cast<std::uint8_t>(clamp(saturate(rgb.z) * 255.0f, 0.0f, 255.0f));
}

Vec3 readPixel(const renderer::ImageRGBA8& img, int x, int y) {
    x = std::clamp(x, 0, static_cast<int>(img.width) - 1);
    y = std::clamp(y, 0, static_cast<int>(img.height) - 1);
    const std::size_t idx = (static_cast<std::size_t>(y) * img.width + static_cast<std::size_t>(x)) * 4u;
    return Vec3{static_cast<float>(img.pixels[idx + 0u]) / 255.0f,
                static_cast<float>(img.pixels[idx + 1u]) / 255.0f,
                static_cast<float>(img.pixels[idx + 2u]) / 255.0f};
}

// Soft 2x2 supersampled ellipse: keeps the silhouette clean at 860x620.
void drawEllipse(renderer::ImageRGBA8& img, float cx, float cy, float rx, float ry,
                 const Vec3& inner, const Vec3& outer, float softness = 1.0f) {
    const float left = cx - rx - 2.0f, right = cx + rx + 2.0f;
    const float top = cy - ry - 2.0f, bottom = cy + ry + 2.0f;
    for (int y = static_cast<int>(top); y <= static_cast<int>(bottom); ++y) {
        for (int x = static_cast<int>(left); x <= static_cast<int>(right); ++x) {
            float coverage = 0.0f;
            Vec3 shade{};
            for (int sy = 0; sy < 2; ++sy) {
                for (int sx = 0; sx < 2; ++sx) {
                    const float px = static_cast<float>(x) + 0.25f + 0.5f * static_cast<float>(sx);
                    const float py = static_cast<float>(y) + 0.25f + 0.5f * static_cast<float>(sy);
                    const float dx = (px - cx) / rx;
                    const float dy = (py - cy) / ry;
                    const float d = std::sqrt(dx * dx + dy * dy);
                    if (d <= 1.0f) {
                        coverage += 0.25f;
                        // Pseudo-normal of the ellipsoid, light from camera-left-above.
                        const float nz = std::sqrt(std::max(0.0f, 1.0f - std::min(1.0f, d * d)));
                        const Vec3 n = normalize(Vec3{dx, -dy, nz});
                        const float ndl = std::max(0.0f, dot(n, normalize(Vec3{-0.45f, 0.55f, 0.70f})));
                        const float rimT = 1.0f - nz;
                        shade = mix(inner, outer, clamp(0.55f - 0.55f * ndl + 0.35f * rimT * rimT, 0.0f, 1.0f));
                    }
                }
            }
            if (coverage <= 0.0f) continue;
            const Vec3 dst = readPixel(img, x, y);
            putPixel(img, x, y, mix(dst, shade, coverage * softness));
        }
    }
}

void drawRect(renderer::ImageRGBA8& img, float cx, float top, float halfWidth, float height,
              const Vec3& color) {
    for (int y = static_cast<int>(top); y <= static_cast<int>(top + height); ++y) {
        for (int x = static_cast<int>(cx - halfWidth); x <= static_cast<int>(cx + halfWidth); ++x) {
            const Vec3 dst = readPixel(img, x, y);
            putPixel(img, x, y, mix(dst, color, 0.92f));
        }
    }
}

} // namespace

// ---------------------------------------------------------------------------
// Hair lab render
// ---------------------------------------------------------------------------
void SakuraEditorLayer::RefreshHairLabRender() {
    if (!hairLabImage_) {
        hairLabImage_ = std::make_shared<Walnut::Image>(kHairLabW, kHairLabH, Walnut::ImageFormat::RGBA);
    }
    if (!hairLabInitialized_) {
        hairChains_.clear();
        hairChainRoots_.clear();
        hairChainDirections_.clear();
        auto addStrand = [this](anime::HairMassKind kind, int joints, Vec3 root, Vec3 dir) {
            anime::JiggleBoneChain chain;
            chain.kind = kind;
            chain.jointCount = joints;
            chain.initialize(root, dir);
            hairChains_.push_back(chain);
            hairChainRoots_.push_back(root);
            hairChainDirections_.push_back(normalize(dir));
        };
        // Ordered back-to-front: the long mass reads behind the skull, the bangs on top.
        addStrand(anime::HairMassKind::LongBackHair, 4, {0.0f, 0.232f, -0.030f}, {0.02f, -1.0f, -0.10f});
        addStrand(anime::HairMassKind::SideLock, 3, {-0.100f, 0.170f, 0.040f}, {-0.16f, -1.0f, 0.08f});
        addStrand(anime::HairMassKind::SideLock, 3, {0.100f, 0.170f, 0.040f}, {0.16f, -1.0f, 0.08f});
        addStrand(anime::HairMassKind::Bangs, 2, {0.0f, 0.238f, 0.062f}, {0.0f, -1.0f, 0.30f});
        hairLabInitialized_ = true;
    }

    // --- advance the jiggle chains (dt is clamped inside the chain) -----------
    const float dt = 1.0f / 60.0f;
    hairLabTime_ += dt;
    hairLabGust_ *= 0.985f;
    const Vec3 headVelocity{
        hairLabGust_ * (1.55f * std::sin(hairLabTime_ * 2.3f) + 0.55f * std::sin(hairLabTime_ * 5.1f)),
        0.0f,
        0.0f};
    const anime::HairCardLod lod = anime::hairCardLodFor(hairLabLod_);
    for (std::size_t i = 0; i < hairChains_.size(); ++i) {
        hairChains_[i].simulate(dt, hairChainRoots_[i], hairChainDirections_[i], headVelocity,
                                lod.springsEnabled && hairLabSprings_);
    }

    // --- compose the portrait ------------------------------------------------
    // Painter's algorithm by design: back hair, then the skull/shoulders, then the
    // front layers. The card rasteriser only sorts cards against each other, so the
    // head must be painted between the two hair passes to occlude the back mass.
    renderer::ImageRGBA8 canvas{};
    canvas.width = kHairLabW;
    canvas.height = kHairLabH;
    canvas.pixels.assign(static_cast<std::size_t>(kHairLabW) * kHairLabH * 4u, 255u);

    const float W = static_cast<float>(kHairLabW);
    const float H = static_cast<float>(kHairLabH);
    const float leftW = -0.5f * kWorldW;
    const float topW = kWorldCenterY + 0.5f * kWorldH;
    auto toPx = [&](float worldX, float worldY) {
        return Vec2{(worldX - leftW) / kWorldW * W, (topW - worldY) / kWorldH * H};
    };

    for (std::uint32_t y = 0u; y < kHairLabH; ++y) {
        for (std::uint32_t x = 0u; x < kHairLabW; ++x) {
            const float u = static_cast<float>(x) / W;
            const float v = static_cast<float>(y) / H;
            Vec3 c = mix(Vec3{0.055f, 0.048f, 0.075f}, Vec3{0.125f, 0.082f, 0.115f}, v);
            const float glow = std::exp(-((u - 0.5f) * (u - 0.5f)) / 0.055f -
                                        ((v - 0.34f) * (v - 0.34f)) / 0.05f);
            c = c + Vec3{0.30f, 0.16f, 0.22f} * (glow * 0.55f);
            const float vignette = 1.0f - 0.38f * std::pow(std::max(0.0f, std::abs(u - 0.5f) * 1.85f), 2.0f);
            c = c * clamp(vignette, 0.35f, 1.0f);
            putPixel(canvas, static_cast<int>(x), static_cast<int>(y), c);
        }
    }

    const Mat4 viewM = lookAt({0.0f, 0.0f, 2.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    const Mat4 projM = orthographic(leftW, -leftW, kWorldCenterY - 0.5f * kWorldH,
                                    kWorldCenterY + 0.5f * kWorldH, 0.1f, 10.0f);
    const Mat4 vpM = projM * viewM;

    anime::HairShadeParams shade{};
    shade.rootColor = {0.52f, 0.22f, 0.34f};
    shade.tipColor = {1.00f, 0.74f, 0.84f};
    shade.lightColor = {1.0f, 0.95f, 0.92f};
    shade.strandFrequency = 11.0f;
    shade.specularStrength = 0.85f;
    shade.ambient = 0.46f;
    shade.alphaClip = 0.34f;

    int shadedTotal = 0;
    auto renderChain = [&](std::size_t i) {
        const bool backMass = (i == 0u);
        const bool bangs = (i == 3u);
        // Cards stay close to camera-facing (small fan) and tile a scalp-wide strip;
        // the curvature lift wraps the mass instead of rotating each card edge-on.
        const float width = backMass ? 0.078f : (bangs ? 0.072f : 0.058f);
        const float fan = backMass ? 0.85f : (bangs ? 0.95f : 0.45f);
        const float spread = backMass ? 0.162f : (bangs ? 0.124f : 0.034f);
        const anime::HairCardMesh mesh = anime::buildHairCardMesh(
            hairChains_[i], lod.cardsAcross, lod.segmentsAlong, width, 0.006f, fan, spread);
        if (mesh.indices.empty()) return;
        shade.rimStrength = bangs ? 0.34f : 0.20f;
        shadedTotal += anime::renderHairCardsOnto(canvas, mesh, vpM, Vec3{0.0f, 0.0f, 2.0f}, shade);
    };

    // 1. The long back mass sits behind the skull.
    if (!hairChains_.empty()) renderChain(0u);

    // 2. Skull, neck, shoulders, face -- painted over the back mass.
    {
        const Vec2 shoulder = toPx(0.0f, -0.285f);
        drawEllipse(canvas, shoulder.x, shoulder.y, 0.50f / kWorldW * W, 0.17f / kWorldH * H,
                    Vec3{0.20f, 0.12f, 0.18f}, Vec3{0.055f, 0.040f, 0.065f});
        const Vec2 neck = toPx(0.0f, -0.035f);
        drawEllipse(canvas, neck.x, neck.y, 0.043f / kWorldW * W, 0.055f / kWorldH * H,
                    Vec3{0.96f, 0.83f, 0.76f}, Vec3{0.62f, 0.47f, 0.45f});
        const Vec2 head = toPx(0.0f, 0.100f);
        drawEllipse(canvas, head.x, head.y, 0.113f / kWorldW * W, 0.134f / kWorldH * H,
                    Vec3{0.99f, 0.90f, 0.84f}, Vec3{0.63f, 0.47f, 0.46f});
        // Eyes + blush keep the portrait readable as a face at a glance.
        const Vec2 eyeL = toPx(-0.047f, 0.078f);
        const Vec2 eyeR = toPx(0.047f, 0.078f);
        const float eyeRx = 0.019f / kWorldW * W;
        const float eyeRy = 0.012f / kWorldH * H;
        drawEllipse(canvas, eyeL.x, eyeL.y, eyeRx, eyeRy, Vec3{0.20f, 0.09f, 0.17f}, Vec3{0.12f, 0.05f, 0.11f});
        drawEllipse(canvas, eyeR.x, eyeR.y, eyeRx, eyeRy, Vec3{0.20f, 0.09f, 0.17f}, Vec3{0.12f, 0.05f, 0.11f});
        drawEllipse(canvas, eyeL.x + eyeRx * 0.35f, eyeL.y - eyeRy * 0.45f, eyeRx * 0.34f, eyeRy * 0.34f,
                    Vec3{1.0f, 0.97f, 0.98f}, Vec3{0.80f, 0.72f, 0.78f});
        drawEllipse(canvas, eyeR.x + eyeRx * 0.35f, eyeR.y - eyeRy * 0.45f, eyeRx * 0.34f, eyeRy * 0.34f,
                    Vec3{1.0f, 0.97f, 0.98f}, Vec3{0.80f, 0.72f, 0.78f});
        const Vec2 blushL = toPx(-0.070f, 0.036f);
        const Vec2 blushR = toPx(0.070f, 0.036f);
        drawEllipse(canvas, blushL.x, blushL.y, 0.024f / kWorldW * W, 0.010f / kWorldH * H,
                    Vec3{0.99f, 0.60f, 0.66f}, Vec3{0.90f, 0.52f, 0.60f}, 0.45f);
        drawEllipse(canvas, blushR.x, blushR.y, 0.024f / kWorldW * W, 0.010f / kWorldH * H,
                    Vec3{0.99f, 0.60f, 0.66f}, Vec3{0.90f, 0.52f, 0.60f}, 0.45f);
        drawRect(canvas, toPx(0.0f, 0.030f).x, toPx(0.0f, 0.030f).y,
                 0.011f / kWorldW * W, 2.0f, Vec3{0.62f, 0.30f, 0.36f});
    }

    // 3. Side locks and bangs on top of the face.
    for (std::size_t i = 1u; i < hairChains_.size(); ++i) renderChain(i);
    hairLabShadedPixels_ = shadedTotal;

    // Fine vignette on top so the cards melt into the backdrop.
    for (std::uint32_t y = 0u; y < kHairLabH; ++y) {
        for (std::uint32_t x = 0u; x < kHairLabW; ++x) {
            const float u = static_cast<float>(x) / W - 0.5f;
            const float v = static_cast<float>(y) / H - 0.5f;
            const float r = std::sqrt(u * u + v * v) * 1.55f;
            const float dark = clamp(1.0f - 0.34f * std::pow(clamp(r, 0.0f, 1.4f), 2.4f), 0.52f, 1.0f);
            const Vec3 c = readPixel(canvas, static_cast<int>(x), static_cast<int>(y)) * dark;
            putPixel(canvas, static_cast<int>(x), static_cast<int>(y), c);
        }
    }

    hairLabImage_->SetData(canvas.pixels.data());
}

// ---------------------------------------------------------------------------
// Governor demo driver
// ---------------------------------------------------------------------------
void SakuraEditorLayer::SetGameLocalizationLanguage(const std::string& langCode) {
    game1Slice_.localization().setActiveLanguage(langCode);
    // Regional Han shapes: tell the RmlUi font engine which CJK face wins for
    // ideographs shared across Noto Sans JP / SC / KR.
    RmlUiSystem::setUnicodeLanguageHint(langCode);
    game1Slice_.uiSuite().applyLocalizedStrings(
        [this](const std::string& k, const std::string& fb) { return game1Slice_.localization().get(k, fb); });
    RefreshGame1ViewportRender();
}

void SakuraEditorLayer::AdvanceAdaptiveQualityDemo(float simulatedSeconds, double frameMs) {
    const float dt = 1.0f / 60.0f;
    const int steps = std::max(1, static_cast<int>(simulatedSeconds / dt));
    for (int i = 0; i < steps; ++i) {
        qualityGovernor_.beginFrame();
        // Slight jitter so p95 is a real percentile, not a constant.
        const double jitter = 1.0 + 0.06 * std::sin(static_cast<double>(i) * 1.7);
        qualityGovernor_.endFrame(frameMs * jitter);
        qualityGovernor_.update(dt);
        qualityFrameHistoryMs_.push_back(static_cast<float>(frameMs * jitter));
        if (qualityFrameHistoryMs_.size() > 120u) {
            qualityFrameHistoryMs_.erase(qualityFrameHistoryMs_.begin());
        }
    }
    qualityDemoHeatSeconds_ += static_cast<int>(simulatedSeconds);
}

// ---------------------------------------------------------------------------
// Panels
// ---------------------------------------------------------------------------
void SakuraEditorLayer::DrawHairCardsLabPanel() {
    ImGui::Begin(ICON_PH_WIND " Hair Cards & Jiggle");
    RefreshHairLabRender();

    const float availW = ImGui::GetContentRegionAvail().x;
    const float imgH = availW * static_cast<float>(kHairLabH) / static_cast<float>(kHairLabW);
    if (ImGui::GetContentRegionAvail().y > imgH + 96.0f) {
        ImGui::Image(hairLabImage_->GetTextureID(), ImVec2(availW, imgH));
    } else {
        ImGui::Image(hairLabImage_->GetTextureID(), ImVec2(availW * 0.72f, imgH * 0.72f));
    }

    if (ImGui::Button(ICON_PH_WIND " Gust")) {
        hairLabGust_ = 1.0f;
    }
    ImGui::SameLine();
    if (ImGui::Button(ICON_PH_FLOWER_LOTUS " Reset Pose")) {
        hairLabInitialized_ = false;
        hairLabGust_ = 0.0f;
        RefreshHairLabRender();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120.0f);
    const char* lodNames[] = {"LOD0 cards+springs", "LOD1 rigid cards", "LOD2 shell"};
    ImGui::Combo("##HairLod", &hairLabLod_, lodNames, 3);
    ImGui::SameLine();
    ImGui::Checkbox("Springs", &hairLabSprings_);

    if (ImGui::CollapsingHeader("Mass layers", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::BeginTable("##HairMasses", 6,
                              ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg |
                                  ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_NoHostExtendX)) {
            ImGui::TableSetupColumn("Layer");
            ImGui::TableSetupColumn("Joints");
            ImGui::TableSetupColumn("Swing");
            ImGui::TableSetupColumn("Stiffness");
            ImGui::TableSetupColumn("Cards");
            ImGui::TableSetupColumn("Springs");
            ImGui::TableHeadersRow();
            for (const auto& chain : hairChains_) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(anime::hairMassKindName(chain.kind));
                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%d", chain.activeJointCount());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextColored(ImVec4(0.98f, 0.72f, 0.83f, 1.0f), "%.1f deg", chain.swingDegrees());
                ImGui::TableSetColumnIndex(3);
                ImGui::Text("%.0f", chain.tuning.stiffness);
                ImGui::TableSetColumnIndex(4);
                ImGui::Text("%d", anime::hairCardLodFor(hairLabLod_).cardsAcross);
                ImGui::TableSetColumnIndex(5);
                ImGui::TextColored(chain.isSleeping() ? ImVec4(0.62f, 0.66f, 0.74f, 1.0f)
                                                      : ImVec4(0.52f, 0.94f, 0.78f, 1.0f),
                                   chain.isSleeping() ? "asleep" : "live");
            }
            ImGui::EndTable();
        }
        const anime::HairCardLod lod = anime::hairCardLodFor(hairLabLod_);
        ImGui::TextDisabled("Budget %d tris  |  shaded pixels %d  |  alpha clip 0.34  |  highlight 140 / 16",
                            lod.triangleBudget, hairLabShadedPixels_);
        ImGui::TextDisabled("No strands, no blended transparency: cards + cutout + Kajiya-Kay lobes only.");
    }
    ImGui::End();
}

void SakuraEditorLayer::DrawAdaptiveQualityPanel() {
    ImGui::Begin(ICON_PH_GAUGE " Adaptive Quality");

    // Live frames feed the same probe the synthetic demo drives.
    const float realDt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
    if (realDt > 0.0f) {
        qualityGovernor_.beginFrame();
        qualityGovernor_.endFrame(static_cast<double>(realDt) * 1000.0);
        qualityGovernor_.update(realDt);
        qualityFrameHistoryMs_.push_back(realDt * 1000.0f);
        if (qualityFrameHistoryMs_.size() > 120u) qualityFrameHistoryMs_.erase(qualityFrameHistoryMs_.begin());
    }

    const auto& g = qualityGovernor_;
    const auto& sc = g.scalers();
    ImGui::TextColored(ImVec4(0.96f, 0.55f, 0.72f, 1.0f), ICON_PH_GAUGE " %s   p95 %.1f ms / budget %.1f ms",
                       qualityTierName(g.tier()), g.probe().p95Ms(), g.frameBudgetMs());
    ImGui::TextDisabled("scale %.0f%%%s   shadows %.0f m   cascades %d   foliage bias %.1f   "
                        "anim LOD %d   particles %.0f%%   target %d fps",
                        static_cast<double>(sc.renderScale) * 100.0, sc.supersample2x ? " (2x SSAA)" : "",
                        static_cast<double>(sc.shadowDistanceMeters), sc.cascadeCount,
                        static_cast<double>(sc.foliageLodBias), sc.animationLod,
                        static_cast<double>(sc.particleDensity) * 100.0, sc.targetFps);

    const ImVec4 tint = g.isThrottling() ? ImVec4(0.99f, 0.42f, 0.42f, 1.0f)
                                         : ImVec4(0.52f, 0.94f, 0.78f, 1.0f);
    ImGui::TextColored(tint, ICON_PH_THERMOMETER " %s   headroom %.0f%%   trend %+.3f C/s   %s",
                       thermalStateName(g.thermalState()), static_cast<double>(g.headroom()) * 100.0,
                       static_cast<double>(g.thermalTrend()), performanceBottleneckName(g.bottleneck()));

    if (ImGui::BeginTable("##QualityLadder", 8,
                          ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerH |
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_NoHostExtendX)) {
        ImGui::TableSetupColumn("Tier");
        ImGui::TableSetupColumn("Scale");
        ImGui::TableSetupColumn("Shadow");
        ImGui::TableSetupColumn("Casc");
        ImGui::TableSetupColumn("Foliage");
        ImGui::TableSetupColumn("Anim");
        ImGui::TableSetupColumn("Parts");
        ImGui::TableSetupColumn("FPS");
        ImGui::TableHeadersRow();
        for (int t = 0; t < static_cast<int>(QualityTier::Count); ++t) {
            const auto tier = static_cast<QualityTier>(t);
            const auto& sc = scalersForTier(tier);
            const bool active = (tier == g.tier());
            ImGui::TableNextRow();
            if (active) {
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, IM_COL32(96, 34, 54, 170));
            }
            ImGui::TableSetColumnIndex(0);
            if (active) {
                ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.87f, 1.0f), "%s *", qualityTierName(tier));
            } else {
                ImGui::TextUnformatted(qualityTierName(tier));
            }
            ImGui::TableSetColumnIndex(1);
            ImGui::Text("%.0f%%%s", static_cast<double>(sc.renderScale) * 100.0, sc.supersample2x ? " 2x" : "");
            ImGui::TableSetColumnIndex(2);
            ImGui::Text("%.0f m", static_cast<double>(sc.shadowDistanceMeters));
            ImGui::TableSetColumnIndex(3);
            ImGui::Text("%d", sc.cascadeCount);
            ImGui::TableSetColumnIndex(4);
            ImGui::Text("%.1f", static_cast<double>(sc.foliageLodBias));
            ImGui::TableSetColumnIndex(5);
            ImGui::Text("%d", sc.animationLod);
            ImGui::TableSetColumnIndex(6);
            ImGui::Text("%.0f%%", static_cast<double>(sc.particleDensity) * 100.0);
            ImGui::TableSetColumnIndex(7);
            ImGui::Text("%d", sc.targetFps);
        }
        ImGui::EndTable();
    }

    if (!qualityFrameHistoryMs_.empty()) {
        ImGui::PlotLines("##FrameMs", qualityFrameHistoryMs_.data(),
                         static_cast<int>(qualityFrameHistoryMs_.size()), 0, "frame ms (p95 drives the tier)",
                         0.0f, 40.0f, ImVec2(-1.0f, 58.0f));
    }

    if (ImGui::Button(ICON_PH_FIRE " Heat spike (GPU)")) {
        qualityGovernor_.setBottleneck(PerformanceBottleneck::GpuBound);
        qualityGovernor_.notifyThermal(ThermalState::Fair, 0.62f, 0.02f);
        AdvanceAdaptiveQualityDemo(4.0f, 21.5);
    }
    ImGui::SameLine();
    if (ImGui::Button(ICON_PH_THERMOMETER_HOT " Rising thermal trend")) {
        qualityGovernor_.setBottleneck(PerformanceBottleneck::GpuBound);
        qualityGovernor_.notifyThermal(ThermalState::Fair, 0.55f, 0.09f);
        AdvanceAdaptiveQualityDemo(3.0f, 17.5);
    }
    ImGui::SameLine();
    if (ImGui::Button(ICON_PH_WIND " Cool down 14 s")) {
        qualityGovernor_.notifyThermal(ThermalState::Nominal, 0.95f, -0.02f);
        qualityGovernor_.setBottleneck(PerformanceBottleneck::GpuBound);
        AdvanceAdaptiveQualityDemo(14.0f, 8.5);
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset")) {
        qualityGovernor_.reset(QualityTier::Max);
        qualityFrameHistoryMs_.clear();
        qualityDemoHeatSeconds_ = 0;
    }

    if (ImGui::CollapsingHeader("Transition log", ImGuiTreeNodeFlags_DefaultOpen)) {
        const auto& log = g.transitions();
        if (log.empty()) {
            ImGui::TextDisabled("No tier change yet: p95 is inside the budget band.");
        }
        const std::size_t first = log.size() > 5u ? log.size() - 5u : 0u;
        for (std::size_t i = first; i < log.size(); ++i) {
            const auto& tr = log[i];
            const bool down = static_cast<int>(tr.to) > static_cast<int>(tr.from);
            ImGui::TextColored(down ? ImVec4(0.99f, 0.55f, 0.45f, 1.0f) : ImVec4(0.52f, 0.94f, 0.78f, 1.0f),
                               "%6.1fs  %s -> %s  p95 %.1f ms",
                               tr.atSeconds, qualityTierName(tr.from), qualityTierName(tr.to),
                               tr.frameP95Ms);
            ImGui::SameLine();
            ImGui::TextDisabled("%s", tr.reason.c_str());
        }
    }
    ImGui::TextDisabled("Degrade: 2 samples > 115%% budget (min dwell 5 s)   "
                        "Recover: 3 samples < 70%% budget (min dwell 10 s)   No asset reloads.");

    ImGui::Spacing();
    if (ImGui::CollapsingHeader("Policy notes", ImGuiTreeNodeFlags_DefaultOpen)) {
        const ImVec4 pink(0.96f, 0.62f, 0.78f, 1.0f);
        ImGui::TextColored(pink, ICON_PH_LIGHTNING " Proactive");
        ImGui::TextWrapped("A trend steeper than +%.2f C/s with headroom under %.0f%% costs a tier before "
                           "the platform throttle warning, so the frame time never has to fall off a cliff.",
                           static_cast<double>(g.thermalTrendThreshold),
                           static_cast<double>(g.thermalHeadroomFloor) * 100.0);
        ImGui::TextColored(pink, ICON_PH_GAUGE " Asymmetric");
        ImGui::TextWrapped("Degrade after %d bad samples (%d s dwell); recover after %d good samples and a "
                           "%d s calm window. Falling fast and climbing slowly is what keeps a phone out of "
                           "an oscillating quality flicker.",
                           g.degradationSamplesRequired, static_cast<int>(g.minDwellSeconds),
                           g.recoverySamplesRequired, static_cast<int>(g.recoveryDwellSeconds));
        ImGui::TextColored(pink, ICON_PH_CUBE " Characters keep the full path");
        ImGui::TextWrapped("Only environment-side knobs move: resolution, shadow distance/cascades, foliage "
                           "bias, animation LOD and particle density. Hair cards, skin SSSS and the "
                           "anisotropic highlight stay on at every tier -- the shipping mobile split.");
        ImGui::TextDisabled("Zone held at %s for %.1f s  |  %u degrade steps, %u recover steps",
                            qualityTierName(g.tier()), g.elapsedSeconds() - (g.transitions().empty()
                                 ? 0.0 : g.transitions().back().atSeconds),
                            g.degradeCount(), g.recoverCount());
    }

    ImGui::End();
}

} // namespace sakura::editor
