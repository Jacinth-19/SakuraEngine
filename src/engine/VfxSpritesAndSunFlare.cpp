#include "sakura/engine/VfxSpritesAndSunFlare.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <numbers>

namespace sakura {

namespace {

float hash21(float x, float y) noexcept {
    const float n = std::sin(x * 127.1f + y * 311.7f) * 43758.5453123f;
    return n - std::floor(n);
}

float smoothNoise(float x, float y) noexcept {
    const float ix = std::floor(x);
    const float iy = std::floor(y);
    const float fx = x - ix;
    const float fy = y - iy;
    const float ux = fx * fx * (3.0f - 2.0f * fx);
    const float uy = fy * fy * (3.0f - 2.0f * fy);
    return lerp(
        lerp(hash21(ix, iy), hash21(ix + 1.0f, iy), ux),
        lerp(hash21(ix, iy + 1.0f), hash21(ix + 1.0f, iy + 1.0f), ux),
        uy);
}

float fbmNoise(float x, float y, int octaves = 4) noexcept {
    float v = 0.0f;
    float a = 0.5f;
    for (int i = 0; i < octaves; ++i) {
        v += a * smoothNoise(x, y);
        x = x * 2.04f + 13.7f;
        y = y * 2.04f - 7.3f;
        a *= 0.5f;
    }
    return v;
}

float nextRand01(std::uint32_t& s) noexcept {
    s ^= s << 13u;
    s ^= s >> 17u;
    s ^= s << 5u;
    return static_cast<float>(s & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

Vec4 sampleBilinearRaw(const ImageData& img, float u, float v) noexcept {
    if (img.width == 0u || img.height == 0u || img.pixels.empty()) return {0.0f, 0.0f, 0.0f, 0.0f};
    const float fx = clamp(u, 0.0f, 1.0f) * static_cast<float>(img.width - 1u);
    const float fy = clamp(v, 0.0f, 1.0f) * static_cast<float>(img.height - 1u);
    const std::uint32_t x0 = static_cast<std::uint32_t>(fx);
    const std::uint32_t y0 = static_cast<std::uint32_t>(fy);
    const std::uint32_t x1 = std::min(x0 + 1u, img.width - 1u);
    const std::uint32_t y1 = std::min(y0 + 1u, img.height - 1u);
    const float tx = fx - static_cast<float>(x0);
    const float ty = fy - static_cast<float>(y0);

    auto px = [&](std::uint32_t x, std::uint32_t y) -> Vec4 {
        const std::size_t i = (static_cast<std::size_t>(y) * img.width + x) * 4u;
        return {
            static_cast<float>(img.pixels[i + 0u]) / 255.0f,
            static_cast<float>(img.pixels[i + 1u]) / 255.0f,
            static_cast<float>(img.pixels[i + 2u]) / 255.0f,
            static_cast<float>(img.pixels[i + 3u]) / 255.0f};
    };

    const Vec4 c00 = px(x0, y0);
    const Vec4 c10 = px(x1, y0);
    const Vec4 c01 = px(x0, y1);
    const Vec4 c11 = px(x1, y1);
    const auto mix4 = [](Vec4 a, Vec4 b, float t) -> Vec4 {
        return {lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t), lerp(a.w, b.w, t)};
    };
    return mix4(mix4(c00, c10, tx), mix4(c01, c11, tx), ty);
}

void compositePixel(std::uint8_t* dst, Vec3 srcRGB, float alpha, bool additive) noexcept {
    const float a = saturate(alpha);
    if (a <= 0.002f) return;
    const float dr = static_cast<float>(dst[0]) / 255.0f;
    const float dg = static_cast<float>(dst[1]) / 255.0f;
    const float db = static_cast<float>(dst[2]) / 255.0f;
    float outR = dr;
    float outG = dg;
    float outB = db;
    if (additive) {
        // Screen-capped HDR additive glow so bright fire/plasma cores look rich without harsh clipping
        outR = 1.0f - (1.0f - dr) * std::exp(-srcRGB.x * a * 1.45f);
        outG = 1.0f - (1.0f - dg) * std::exp(-srcRGB.y * a * 1.45f);
        outB = 1.0f - (1.0f - db) * std::exp(-srcRGB.z * a * 1.45f);
    } else {
        outR = lerp(dr, saturate(srcRGB.x), a);
        outG = lerp(dg, saturate(srcRGB.y), a);
        outB = lerp(db, saturate(srcRGB.z), a);
    }
    dst[0] = static_cast<std::uint8_t>(clamp(outR * 255.0f, 0.0f, 255.0f));
    dst[1] = static_cast<std::uint8_t>(clamp(outG * 255.0f, 0.0f, 255.0f));
    dst[2] = static_cast<std::uint8_t>(clamp(outB * 255.0f, 0.0f, 255.0f));
}

} // namespace

const char* vfxSpriteKindName(VfxSpriteKind kind) noexcept {
    switch (kind) {
    case VfxSpriteKind::FireFlameFlipbook:  return "Roaring Fire 4x4 Flipbook";
    case VfxSpriteKind::SmokePlumeFlipbook: return "Volumetric Smoke 4x4 Flipbook";
    case VfxSpriteKind::SciFiPlasmaFlipbook:return "Sci-Fi Plasma Core 4x4 Flipbook";
    case VfxSpriteKind::SakuraMagicBurst:   return "Sakura Magic Seal 4x4 Flipbook";
    case VfxSpriteKind::ShockwaveSparks:    return "Shockwave & Sparks 4x4 Flipbook";
    case VfxSpriteKind::ExplosionFireball:  return "Fireball Explosion 4x4 Flipbook";
    case VfxSpriteKind::ElectricArcZap:     return "Electric Arc Discharge 4x4 Flipbook";
    case VfxSpriteKind::DustPuff:           return "Ground Dust Puff 4x4 Flipbook";
    case VfxSpriteKind::WaterSplashCrown:   return "Water Crown Splash 4x4 Flipbook";
    case VfxSpriteKind::EmberMote:          return "Drifting Ember Mote 4x4 Flipbook";
    case VfxSpriteKind::SwordSlashArc:      return "Katana Slash Arc 4x4 Flipbook";
    case VfxSpriteKind::HealSparkle:        return "Healing Sparkle 4x4 Flipbook";
    case VfxSpriteKind::LensGlint:          return "Lens Glint Star 4x4 Flipbook";
    default:                                return "Flipbook";
    }
}

const char* vfxSpriteDefaultPath(VfxSpriteKind kind) noexcept {
    switch (kind) {
    case VfxSpriteKind::FireFlameFlipbook:  return "assets/textures/vfx/vfx_fire_flipbook.png";
    case VfxSpriteKind::SmokePlumeFlipbook: return "assets/textures/vfx/vfx_smoke_plume_flipbook.png";
    case VfxSpriteKind::SciFiPlasmaFlipbook:return "assets/textures/vfx/vfx_plasma_scifi_flipbook.png";
    case VfxSpriteKind::SakuraMagicBurst:   return "assets/textures/vfx/vfx_magic_sakura_burst.png";
    case VfxSpriteKind::ShockwaveSparks:    return "assets/textures/vfx/vfx_shockwave_sparks.png";
    case VfxSpriteKind::ExplosionFireball:  return "assets/textures/vfx/vfx_explosion_fireball.png";
    case VfxSpriteKind::ElectricArcZap:     return "assets/textures/vfx/vfx_electric_arc.png";
    case VfxSpriteKind::DustPuff:           return "assets/textures/vfx/vfx_dust_puff.png";
    case VfxSpriteKind::WaterSplashCrown:   return "assets/textures/vfx/vfx_water_splash.png";
    case VfxSpriteKind::EmberMote:          return "assets/textures/vfx/vfx_ember_mote.png";
    case VfxSpriteKind::SwordSlashArc:      return "assets/textures/vfx/vfx_sword_slash_arc.png";
    case VfxSpriteKind::HealSparkle:        return "assets/textures/vfx/vfx_heal_sparkle.png";
    case VfxSpriteKind::LensGlint:          return "assets/textures/vfx/vfx_lens_glint.png";
    default:                                return "assets/textures/vfx/vfx_fire_flipbook.png";
    }
}

const char* aaaVfxPresetName(AaaVfxPreset preset) noexcept {
    switch (preset) {
    case AaaVfxPreset::CampfireFlameAndSmoke:      return "Non-Sci-Fi: Roaring Fire & Smoke Plume";
    case AaaVfxPreset::ExplosionFireballShockwave: return "Non-Sci-Fi: Fireball Burst & Shockwave";
    case AaaVfxPreset::SakuraMysticVortex:         return "Non-Sci-Fi: Sakura Mystic Rune Vortex";
    case AaaVfxPreset::SciFiPlasmaCoreAnomaly:     return "Sci-Fi: Cyber Plasma Core Anomaly";
    case AaaVfxPreset::SciFiHexShieldImpact:       return "Sci-Fi: Hex Forcefield Ripple Impact";
    case AaaVfxPreset::SciFiThrusterIonPlume:      return "Sci-Fi: Blue-White Ion Thruster Jet";
    case AaaVfxPreset::ExplosionFireballBurst:     return "Non-Sci-Fi: Rolling Fireball Explosion";
    case AaaVfxPreset::DustKickUp:                 return "Non-Sci-Fi: Ground Dust Kick-Up";
    case AaaVfxPreset::WaterSplashBurst:           return "Non-Sci-Fi: Water Crown Splash";
    case AaaVfxPreset::SwordSlashTrail:            return "Non-Sci-Fi: Katana Slash Crescent";
    case AaaVfxPreset::EmberRiseDrift:             return "Non-Sci-Fi: Drifting Amber Embers";
    case AaaVfxPreset::HealSparkleAura:            return "Non-Sci-Fi: Rising Healing Sparkles";
    case AaaVfxPreset::ElectricArcDischarge:       return "Sci-Fi: Electric Plasma Arc Discharge";
    }
    return "VFX Preset";
}

void VfxSpriteAtlasLibrary::generateAllAtlases(std::uint32_t atlasResolution) {
    const std::uint32_t res = std::max(64u, atlasResolution);
    const std::uint32_t cell = res / 4u;
    atlases_.assign(static_cast<std::size_t>(VfxSpriteKind::Count), {});

    for (std::size_t k = 0; k < static_cast<std::size_t>(VfxSpriteKind::Count); ++k) {
        const auto kind = static_cast<VfxSpriteKind>(k);
        ImageData img{};
        img.width = res;
        img.height = res;
        img.srgb = true;
        img.pixels.assign(static_cast<std::size_t>(res) * res * 4u, 0u);

        for (std::uint32_t row = 0; row < 4u; ++row) {
            for (std::uint32_t col = 0; col < 4u; ++col) {
                const int frameIdx = static_cast<int>(row * 4u + col);
                const float phase = static_cast<float>(frameIdx) / 15.0f;

                for (std::uint32_t ly = 0; ly < cell; ++ly) {
                    const float v = (static_cast<float>(ly) + 0.5f) / static_cast<float>(cell); // 0=top, 1=bottom
                    for (std::uint32_t lx = 0; lx < cell; ++lx) {
                        const float u = (static_cast<float>(lx) + 0.5f) / static_cast<float>(cell);
                        const float nx = (u - 0.5f) * 2.0f;
                        const float ny = (v - 0.5f) * 2.0f;
                        const float r = std::sqrt(nx * nx + ny * ny);
                        const float ang = std::atan2(ny, nx);

                        Vec3 rgb{0.0f, 0.0f, 0.0f};
                        float alpha = 0.0f;

                        if (kind == VfxSpriteKind::FireFlameFlipbook) {
                            // Teardrop flame rising upward (v=1 base, v=0 tip) with domain-warped FBM tongues!
                            const float widthEnv = lerp(0.22f, 0.78f, std::pow(v, 0.65f));
                            const float warp = (fbmNoise(nx * 2.6f + phase * 1.4f, v * 4.2f - phase * 5.2f, 4) - 0.5f) * 0.65f;
                            const float d = std::abs(nx + warp * (1.0f - v * 0.5f)) / std::max(0.08f, widthEnv);
                            const float verticalFade = smoothstep(0.02f, 0.25f, v) * (1.0f - smoothstep(0.84f, 0.99f, v));
                            const float erosion = fbmNoise(u * 6.5f, v * 7.5f - phase * 6.8f, 4);
                            const float heat = saturate((1.0f - d) * verticalFade * (0.62f + 0.65f * erosion) * (1.0f - phase * 0.35f));
                            alpha = smoothstep(0.14f, 0.62f, heat);
                            // Blackbody ramp: dark crimson -> blazing orange -> incandescent white-gold core
                            if (heat < 0.45f) {
                                rgb = mix(Vec3{0.48f, 0.05f, 0.02f}, Vec3{1.0f, 0.38f, 0.05f}, heat / 0.45f);
                            } else {
                                rgb = mix(Vec3{1.0f, 0.38f, 0.05f}, Vec3{1.0f, 0.95f, 0.72f}, (heat - 0.45f) / 0.55f);
                            }
                        } else if (kind == VfxSpriteKind::SmokePlumeFlipbook) {
                            // Billowing multi-lobe volumetric smoke puff with top-left warm rim lighting!
                            const float expand = lerp(0.52f, 0.92f, phase);
                            const float puff = fbmNoise(nx * 2.4f + phase * 1.8f, ny * 2.4f - phase * 2.1f, 4);
                            const float density = saturate((1.0f - r / expand) * 1.35f + (puff - 0.5f) * 0.72f);
                            alpha = smoothstep(0.15f, 0.75f, density) * (1.0f - phase * 0.58f);
                            // Directional normal approximation for lit volumetric smoke!
                            const float lightTerm = saturate(0.55f - nx * 0.28f - ny * 0.36f + puff * 0.25f);
                            rgb = mix(Vec3{0.16f, 0.17f, 0.22f}, Vec3{0.68f, 0.64f, 0.66f}, lightTerm);
                        } else if (kind == VfxSpriteKind::SciFiPlasmaFlipbook) {
                            // Sci-Fi Cyan/Magenta Plasma Core + Rotating Hex Telemetry Ring + Electric Filaments!
                            const float rotAng = ang + phase * 2.0f * std::numbers::pi_v<float>;
                            const float core = std::exp(-r * r * 7.5f);
                            const float arcNoise = fbmNoise(std::cos(rotAng) * 3.2f + r * 4.5f, std::sin(rotAng) * 3.2f - phase * 5.0f, 4);
                            const float ringR = lerp(0.28f, 0.82f, phase);
                            const float ring = std::exp(-std::pow((r - ringR) * 11.0f, 2.0f));
                            const float filaments = smoothstep(0.60f, 0.86f, arcNoise) * (1.0f - smoothstep(0.75f, 0.98f, r));
                            const float e = saturate(core * 1.2f + ring * 0.85f + filaments * 0.95f);
                            alpha = saturate(e);
                            rgb = mix(Vec3{0.08f, 0.88f, 1.0f}, Vec3{0.96f, 0.24f, 0.92f}, saturate(ring + filaments * 0.5f)) +
                                  Vec3{core * 0.8f, core * 0.9f, core * 1.0f};
                        } else if (kind == VfxSpriteKind::SakuraMagicBurst) {
                            // 5-fold Sakura Mystic Seal + Starlight Cross!
                            const float rotA = ang + phase * std::numbers::pi_v<float>;
                            const float petalMod = 0.52f + 0.22f * std::cos(5.0f * rotA);
                            const float sealRing = std::exp(-std::pow((r - petalMod) * 14.0f, 2.0f));
                            const float star = std::exp(-std::abs(nx) * 9.0f) * std::exp(-r * 2.5f) +
                                               std::exp(-std::abs(ny) * 9.0f) * std::exp(-r * 2.5f);
                            alpha = saturate((sealRing + star * (1.0f - phase * 0.4f)) * (1.0f - smoothstep(0.86f, 1.0f, r)));
                            rgb = mix(Vec3{1.0f, 0.46f, 0.78f}, Vec3{1.0f, 0.92f, 0.96f}, saturate(star));
                        } else if (kind == VfxSpriteKind::ExplosionFireball) {
                            // Rolling fireball: hot white core dissolving into a turbulent orange rim.
                            const float expand = lerp(0.34f, 0.96f, std::pow(phase, 0.72f));
                            const float turb = fbmNoise(nx * 3.1f + phase * 2.4f, ny * 3.1f - phase * 3.1f, 4);
                            const float d = r / expand + (turb - 0.5f) * 0.55f;
                            const float heat = saturate((1.0f - d) * 1.55f) * (1.0f - phase * 0.62f);
                            alpha = smoothstep(0.05f, 0.52f, heat);
                            rgb = (heat < 0.42f)
                                      ? mix(Vec3{0.32f, 0.03f, 0.01f}, Vec3{1.0f, 0.42f, 0.06f}, heat / 0.42f)
                                      : mix(Vec3{1.0f, 0.42f, 0.06f}, Vec3{1.0f, 0.97f, 0.80f}, (heat - 0.42f) / 0.58f);
                        } else if (kind == VfxSpriteKind::ElectricArcZap) {
                            // Forked plasma lightning arcing top-to-bottom with a hot blue-white core.
                            const float fork = fbmNoise(ny * 4.6f + phase * 7.0f, phase * 3.1f, 3) - 0.5f;
                            const float bolt = std::abs(nx - fork * 0.85f * std::sin(ny * 6.2f + phase * 9.0f));
                            const float coreBolt = std::exp(-bolt * bolt * 120.0f);
                            const float glowBolt = std::exp(-bolt * bolt * 16.0f) * 0.45f;
                            const float branch = std::pow(std::max(0.0f, std::sin(ny * 11.0f + phase * 14.0f)), 8.0f) *
                                                 std::exp(-std::abs(nx) * 5.0f) * 0.6f;
                            float e = (coreBolt + glowBolt + branch) * (1.0f - smoothstep(0.62f, 0.98f, std::abs(nx)));
                            e *= 0.55f + 0.45f * std::abs(std::sin(phase * 22.0f + ny * 4.0f));
                            alpha = saturate(e);
                            rgb = mix(Vec3{0.30f, 0.72f, 1.0f}, Vec3{0.94f, 0.99f, 1.0f}, saturate(coreBolt * 1.4f));
                        } else if (kind == VfxSpriteKind::DustPuff) {
                            // Low, wide, semi-opaque dust cloud that expands and settles.
                            const float env = lerp(0.42f, 0.98f, std::pow(phase, 0.6f));
                            const float dd = std::sqrt(nx * nx + ny * ny * 2.6f);
                            const float puff = fbmNoise(nx * 3.4f + phase * 2.2f, ny * 3.4f - phase * 1.6f, 4);
                            alpha = smoothstep(0.72f, 0.10f, dd / env + (puff - 0.5f) * 0.55f) *
                                    (1.0f - phase * 0.66f);
                            rgb = mix(Vec3{0.58f, 0.50f, 0.40f}, Vec3{0.88f, 0.81f, 0.69f}, puff);
                        } else if (kind == VfxSpriteKind::WaterSplashCrown) {
                            // Crown splash: rising column plus a ring of flung droplets.
                            const float colW = 0.085f + 0.20f * (1.0f - phase);
                            const float column = std::exp(-std::pow(nx / colW, 2.0f)) *
                                                 (1.0f - smoothstep(0.10f, 0.70f + phase * 0.25f, 1.0f - v));
                            const float dropAng = phase * 6.0f;
                            const float dropletRing = std::exp(-std::pow((r - lerp(0.18f, 0.92f, phase)) * 10.0f, 2.0f)) *
                                                      std::pow(std::max(0.0f, std::cos(ang * 9.0f + dropAng)), 6.0f);
                            alpha = saturate(column * 0.9f + dropletRing * 0.85f) * (1.0f - phase * 0.45f);
                            rgb = mix(Vec3{0.34f, 0.62f, 0.92f}, Vec3{0.88f, 0.97f, 1.0f}, saturate(column * 1.2f));
                        } else if (kind == VfxSpriteKind::EmberMote) {
                            // Small drifting amber ember with a soft flickering halo.
                            const float rad = 0.16f + 0.05f * std::sin(phase * 21.0f);
                            const float d = r / std::max(0.02f, rad);
                            const float flicker = 0.55f + 0.45f * std::sin(phase * 31.0f + ang * 3.0f);
                            const float coreE = std::exp(-d * d * 2.1f);
                            const float halo = std::exp(-d * d * 0.35f) * 0.35f; // soft bloom halo
                            alpha = saturate((coreE + halo) * flicker * (1.0f - phase * 0.50f));
                            rgb = mix(Vec3{1.0f, 0.32f, 0.04f}, Vec3{1.0f, 0.88f, 0.52f}, (1.0f - phase) * flicker);
                        } else if (kind == VfxSpriteKind::SwordSlashArc) {
                            // Katana crescent trail sweeping across the cell.
                            const float sweep = ang - (phase * 2.3f - 1.15f);
                            const float band = std::exp(-std::pow((r - 0.60f) * 9.0f, 2.0f));
                            const float arcMask = smoothstep(-0.55f, 0.85f, std::cos(sweep)) *
                                                  (1.0f - smoothstep(0.86f, 1.05f, r));
                            const float tip = std::pow(std::max(0.0f, std::sin(sweep * 2.0f + phase * 4.0f)), 6.0f) * band;
                            alpha = saturate(band * arcMask * (1.0f - phase * 0.35f) + tip * 0.8f);
                            rgb = mix(Vec3{1.0f, 0.86f, 0.94f}, Vec3{1.0f, 0.42f, 0.68f}, saturate(r * 0.9f));
                        } else if (kind == VfxSpriteKind::HealSparkle) {
                            // Soft healing glow plus four-point starlight twinkles drifting upward.
                            const float tw = fbmNoise(nx * 5.4f + 11.0f, ny * 5.4f - phase * 1.8f, 2);
                            const float glow = std::exp(-r * r * 4.0f);
                            const float rays = std::exp(-(std::abs(nx) * 0.8f + std::abs(ny)) * 7.0f) +
                                               std::exp(-(std::abs(nx) + std::abs(ny) * 0.8f) * 7.0f);
                            const float twinkle = 0.45f + 0.55f * std::pow(std::max(0.0f, std::sin(tw * 34.0f + phase * 18.0f)), 3.0f);
                            alpha = saturate((glow * 0.80f + rays * 0.65f) * twinkle *
                                             (1.0f - smoothstep(0.60f, 0.98f, r)));
                            rgb = mix(Vec3{0.55f, 1.0f, 0.72f}, Vec3{0.94f, 1.0f, 0.96f}, saturate(rays * 0.6f + twinkle * 0.4f));
                        } else if (kind == VfxSpriteKind::LensGlint) {
                            // Four-point anamorphic lens glint used by the sun-flare overlays.
                            const float horiz = std::exp(-std::abs(ny) * 130.0f) * std::exp(-std::abs(nx) * 1.5f);
                            const float vert = std::exp(-std::abs(nx) * 165.0f) * std::exp(-std::abs(ny) * 3.4f);
                            const float coreG = std::exp(-r * r * 46.0f);
                            alpha = saturate((horiz + vert) * 0.85f + coreG) * (1.0f - phase * 0.30f);
                            rgb = mix(Vec3{1.0f, 0.86f, 0.62f}, Vec3{0.86f, 0.95f, 1.0f}, saturate(vert * 2.0f));
                        } else {
                            // Shockwave Ring + Forged Radial Sparks!
                            const float shockR = lerp(0.14f, 0.90f, std::pow(phase, 0.65f));
                            const float ring = std::exp(-std::pow((r - shockR) * 13.0f, 2.0f)) * (1.0f - phase * 0.55f);
                            const float ray = std::pow(std::max(0.0f, std::cos(ang * 10.0f + phase * 3.0f)), 14.0f) *
                                              smoothstep(0.1f, shockR, r) * (1.0f - smoothstep(shockR, shockR + 0.15f, r));
                            alpha = saturate(ring + ray * 1.2f);
                            rgb = mix(Vec3{1.0f, 0.58f, 0.16f}, Vec3{1.0f, 0.96f, 0.80f}, saturate(ray + ring * 0.5f));
                        }

                        const std::uint32_t gx = col * cell + lx;
                        const std::uint32_t gy = row * cell + ly;
                        const std::size_t idx = (static_cast<std::size_t>(gy) * res + gx) * 4u;
                        img.pixels[idx + 0u] = static_cast<std::uint8_t>(clamp(rgb.x * 255.0f, 0.0f, 255.0f));
                        img.pixels[idx + 1u] = static_cast<std::uint8_t>(clamp(rgb.y * 255.0f, 0.0f, 255.0f));
                        img.pixels[idx + 2u] = static_cast<std::uint8_t>(clamp(rgb.z * 255.0f, 0.0f, 255.0f));
                        img.pixels[idx + 3u] = static_cast<std::uint8_t>(clamp(alpha * 255.0f, 0.0f, 255.0f));
                    }
                }
            }
        }
        atlases_[k] = std::move(img);
    }
    generated_ = true;
}

bool VfxSpriteAtlasLibrary::exportAllPngsToDisk(const std::string& folder) const {
    if (!generated_) return false;
    std::filesystem::create_directories(folder);
    bool ok = true;
    for (std::size_t k = 0; k < atlases_.size(); ++k) {
        const auto& src = atlases_[k];
        renderer::ImageRGBA8 out{};
        out.width = src.width;
        out.height = src.height;
        out.pixels = src.pixels;
        const std::filesystem::path p = std::filesystem::path(folder) /
                                        std::filesystem::path(vfxSpriteDefaultPath(static_cast<VfxSpriteKind>(k))).filename();
        ok = renderer::SoftwareRenderer::savePng(p.string(), out) && ok;
    }
    return ok;
}

const ImageData& VfxSpriteAtlasLibrary::atlas(VfxSpriteKind kind) const noexcept {
    static const ImageData kEmpty{};
    const auto idx = static_cast<std::size_t>(kind);
    return (idx < atlases_.size()) ? atlases_[idx] : kEmpty;
}

Vec4 VfxSpriteAtlasLibrary::sampleFlipbookFrame(
    const ImageData& atlas,
    Vec2 localUV,
    float normalizedLife,
    int cols,
    int rows) noexcept {
    const int total = std::max(1, cols * rows);
    const float exactFrame = clamp(normalizedLife, 0.0f, 0.999f) * static_cast<float>(total - 1);
    const int f0 = static_cast<int>(std::floor(exactFrame));
    const int f1 = std::min(total - 1, f0 + 1);
    const float blend = exactFrame - static_cast<float>(f0);

    auto sampleAtFrame = [&](int f) -> Vec4 {
        const int c = f % cols;
        const int r = f / cols;
        const float u = (clamp(localUV.x, 0.02f, 0.98f) + static_cast<float>(c)) / static_cast<float>(cols);
        const float v = (clamp(localUV.y, 0.02f, 0.98f) + static_cast<float>(r)) / static_cast<float>(rows);
        return sampleBilinearRaw(atlas, u, v);
    };

    const Vec4 a = sampleAtFrame(f0);
    const Vec4 b = sampleAtFrame(f1);
    return {lerp(a.x, b.x, blend), lerp(a.y, b.y, blend), lerp(a.z, b.z, blend), lerp(a.w, b.w, blend)};
}

FlipbookVfxEmitter FlipbookVfxEmitter::createPreset(AaaVfxPreset preset, Vec3 worldPos) {
    FlipbookVfxEmitter e{};
    e.preset = preset;
    e.worldPosition = worldPos;
    e.name = aaaVfxPresetName(preset);
    e.burst(28);
    return e;
}

void FlipbookVfxEmitter::spawnSingleParticle(bool burstMode) {
    FlipbookParticle p{};
    const float r1 = nextRand01(rng_);
    const float r2 = nextRand01(rng_);
    const float r3 = nextRand01(rng_);
    const float theta = r1 * 2.0f * std::numbers::pi_v<float>;

    switch (preset) {
    case AaaVfxPreset::CampfireFlameAndSmoke: {
        const float layerRoll = nextRand01(rng_);
        if (layerRoll < 0.52f) {
            // Roaring Fire Core Tongue!
            p.spriteKind = VfxSpriteKind::FireFlameFlipbook;
            p.position = worldPosition + Vec3{std::cos(theta) * 0.14f * r2, 0.05f, std::sin(theta) * 0.14f * r2};
            p.velocity = {std::cos(theta) * 0.18f, 0.95f + r3 * 0.75f, std::sin(theta) * 0.18f};
            p.lifetime = 0.75f + r2 * 0.45f;
            p.startSize = 0.42f * emissionScale;
            p.endSize = 0.22f * emissionScale;
            p.colorStart = {1.0f, 0.92f, 0.68f, 0.96f};
            p.colorEnd = {0.95f, 0.24f, 0.05f, 0.0f};
            p.additive = true;
        } else if (layerRoll < 0.84f) {
            // Volumetric Smoke Plume rising above the flames!
            p.spriteKind = VfxSpriteKind::SmokePlumeFlipbook;
            p.position = worldPosition + Vec3{std::cos(theta) * 0.16f, 0.42f + r2 * 0.22f, std::sin(theta) * 0.16f};
            p.velocity = {0.15f + (r2 - 0.5f) * 0.25f, 0.78f + r3 * 0.48f, (r1 - 0.5f) * 0.22f};
            p.lifetime = 1.65f + r3 * 0.85f;
            p.startSize = 0.34f * emissionScale;
            p.endSize = 0.96f * emissionScale;
            p.colorStart = {0.55f, 0.48f, 0.46f, 0.52f};
            p.colorEnd = {0.22f, 0.24f, 0.30f, 0.0f};
            p.additive = false;
        } else {
            // Rising Hot Forged Sparks!
            p.spriteKind = VfxSpriteKind::ShockwaveSparks;
            p.position = worldPosition + Vec3{0.0f, 0.15f, 0.0f};
            p.velocity = {std::cos(theta) * 0.75f, 1.85f + r3 * 1.4f, std::sin(theta) * 0.75f};
            p.lifetime = 0.85f + r2 * 0.45f;
            p.startSize = 0.14f * emissionScale;
            p.endSize = 0.05f * emissionScale;
            p.colorStart = {1.0f, 0.82f, 0.35f, 1.0f};
            p.colorEnd = {1.0f, 0.28f, 0.04f, 0.0f};
            p.additive = true;
            p.velocityStretch = true;
        }
        break;
    }
    case AaaVfxPreset::ExplosionFireballShockwave: {
        const float roll = nextRand01(rng_);
        p.spriteKind = (roll < 0.45f) ? VfxSpriteKind::FireFlameFlipbook :
                       (roll < 0.75f) ? VfxSpriteKind::ShockwaveSparks : VfxSpriteKind::SmokePlumeFlipbook;
        const float spd = burstMode ? (1.2f + r2 * 2.2f) : (0.5f + r2 * 1.1f);
        p.position = worldPosition + Vec3{std::cos(theta) * 0.15f, 0.2f, std::sin(theta) * 0.15f};
        p.velocity = {std::cos(theta) * spd, 0.6f + r3 * 1.6f, std::sin(theta) * spd};
        p.lifetime = 0.9f + r3 * 0.6f;
        p.startSize = 0.48f * emissionScale;
        p.endSize = 1.05f * emissionScale;
        p.colorStart = {1.0f, 0.86f, 0.48f, 0.95f};
        p.colorEnd = {0.35f, 0.12f, 0.08f, 0.0f};
        p.additive = (p.spriteKind != VfxSpriteKind::SmokePlumeFlipbook);
        break;
    }
    case AaaVfxPreset::SakuraMysticVortex: {
        p.spriteKind = VfxSpriteKind::SakuraMagicBurst;
        const float rad = 0.35f + r2 * 0.65f;
        p.position = worldPosition + Vec3{std::cos(theta) * rad, r3 * 1.2f, std::sin(theta) * rad};
        p.velocity = {-std::sin(theta) * 1.25f, 0.55f + r2 * 0.45f, std::cos(theta) * 1.25f};
        p.lifetime = 1.35f + r3 * 0.65f;
        p.startSize = 0.28f * emissionScale;
        p.endSize = 0.46f * emissionScale;
        p.colorStart = {1.0f, 0.66f, 0.88f, 0.95f};
        p.colorEnd = {0.62f, 0.36f, 0.98f, 0.0f};
        p.additive = true;
        break;
    }
    case AaaVfxPreset::SciFiPlasmaCoreAnomaly: {
        const float roll = nextRand01(rng_);
        p.spriteKind = (roll < 0.72f) ? VfxSpriteKind::SciFiPlasmaFlipbook : VfxSpriteKind::ShockwaveSparks;
        p.position = worldPosition + Vec3{std::cos(theta) * 0.22f * r2, 0.85f + (r3 - 0.5f) * 0.35f, std::sin(theta) * 0.22f * r2};
        p.velocity = {-std::sin(theta) * 0.65f, (r2 - 0.45f) * 0.55f, std::cos(theta) * 0.65f};
        p.lifetime = 0.95f + r3 * 0.55f;
        p.startSize = 0.46f * emissionScale;
        p.endSize = 0.78f * emissionScale;
        p.colorStart = {0.16f, 0.94f, 1.0f, 0.95f};
        p.colorEnd = {0.96f, 0.22f, 0.92f, 0.0f};
        p.additive = true;
        break;
    }
    case AaaVfxPreset::SciFiHexShieldImpact: {
        p.spriteKind = VfxSpriteKind::SciFiPlasmaFlipbook;
        p.position = worldPosition + Vec3{(r1 - 0.5f) * 0.5f, 1.0f + (r2 - 0.5f) * 0.5f, 0.35f};
        p.velocity = {(r1 - 0.5f) * 0.35f, (r2 - 0.5f) * 0.35f, 0.25f};
        p.lifetime = 0.70f + r3 * 0.35f;
        p.startSize = 0.32f * emissionScale;
        p.endSize = 0.92f * emissionScale;
        p.colorStart = {0.22f, 0.88f, 1.0f, 0.95f};
        p.colorEnd = {0.10f, 0.42f, 1.0f, 0.0f};
        p.additive = true;
        break;
    }
    case AaaVfxPreset::SciFiThrusterIonPlume: {
        p.spriteKind = (r2 < 0.65f) ? VfxSpriteKind::SciFiPlasmaFlipbook : VfxSpriteKind::FireFlameFlipbook;
        p.position = worldPosition + Vec3{(r1 - 0.5f) * 0.08f, 0.65f, (r3 - 0.5f) * 0.08f};
        p.velocity = {(r1 - 0.5f) * 0.22f, 2.4f + r2 * 1.2f, (r3 - 0.5f) * 0.22f};
        p.lifetime = 0.42f + r3 * 0.22f;
        p.startSize = 0.30f * emissionScale;
        p.endSize = 0.12f * emissionScale;
        p.colorStart = {0.48f, 0.95f, 1.0f, 1.0f};
        p.colorEnd = {0.12f, 0.35f, 1.0f, 0.0f};
        p.additive = true;
        p.velocityStretch = true;
        break;
    }
    case AaaVfxPreset::ExplosionFireballBurst: {
        const float roll = nextRand01(rng_);
        p.spriteKind = (roll < 0.52f) ? VfxSpriteKind::ExplosionFireball
                                      : (roll < 0.82f ? VfxSpriteKind::SmokePlumeFlipbook
                                                      : VfxSpriteKind::ShockwaveSparks);
        const float spd = burstMode ? (1.0f + r2 * 2.4f) : (0.4f + r2 * 1.0f);
        p.position = worldPosition + Vec3{std::cos(theta) * 0.12f, 0.28f, std::sin(theta) * 0.12f};
        p.velocity = {std::cos(theta) * spd, 0.45f + r3 * 1.5f, std::sin(theta) * spd};
        p.lifetime = 0.75f + r3 * 0.55f;
        p.startSize = 0.62f * emissionScale;
        p.endSize = 1.35f * emissionScale;
        p.colorStart = {1.0f, 0.90f, 0.58f, 0.98f};
        p.colorEnd = {0.30f, 0.10f, 0.06f, 0.0f};
        p.additive = (p.spriteKind != VfxSpriteKind::SmokePlumeFlipbook);
        break;
    }
    case AaaVfxPreset::DustKickUp: {
        p.spriteKind = VfxSpriteKind::DustPuff;
        p.position = worldPosition + Vec3{(r1 - 0.5f) * 0.30f, 0.06f + r3 * 0.10f, (r2 - 0.5f) * 0.30f};
        p.velocity = {(r1 - 0.5f) * 0.55f, 0.14f + r3 * 0.26f, (r2 - 0.5f) * 0.55f};
        p.lifetime = 0.85f + r2 * 0.55f;
        p.startSize = 0.30f * emissionScale;
        p.endSize = 0.85f * emissionScale;
        p.colorStart = {0.72f, 0.64f, 0.52f, 0.45f};
        p.colorEnd = {0.56f, 0.50f, 0.42f, 0.0f};
        p.additive = false;
        p.angularVel = (r2 - 0.5f) * 0.8f;
        break;
    }
    case AaaVfxPreset::WaterSplashBurst: {
        p.spriteKind = VfxSpriteKind::WaterSplashCrown;
        p.position = worldPosition + Vec3{std::cos(theta) * 0.18f * r2, 0.05f, std::sin(theta) * 0.18f * r2};
        p.velocity = {std::cos(theta) * (0.9f + r3 * 1.4f), 1.6f + r2 * 1.5f, std::sin(theta) * (0.9f + r3 * 1.4f)};
        p.lifetime = 0.55f + r2 * 0.35f;
        p.startSize = 0.26f * emissionScale;
        p.endSize = 0.40f * emissionScale;
        p.colorStart = {0.78f, 0.93f, 1.0f, 0.92f};
        p.colorEnd = {0.32f, 0.58f, 0.90f, 0.0f};
        p.additive = true;
        break;
    }
    case AaaVfxPreset::SwordSlashTrail: {
        const float roll = nextRand01(rng_);
        p.spriteKind = (roll < 0.70f) ? VfxSpriteKind::SwordSlashArc : VfxSpriteKind::ShockwaveSparks;
        p.position = worldPosition + Vec3{(r1 - 0.5f) * 0.45f, 0.9f + (r2 - 0.5f) * 0.55f, 0.10f + (r3 - 0.5f) * 0.25f};
        p.velocity = {(r1 - 0.5f) * 1.4f, 0.35f + r3 * 0.55f, 0.22f};
        p.lifetime = 0.26f + r2 * 0.20f;
        p.startSize = 0.95f * emissionScale;
        p.endSize = 1.30f * emissionScale;
        p.colorStart = {1.0f, 0.92f, 0.98f, 0.95f};
        p.colorEnd = {1.0f, 0.38f, 0.66f, 0.0f};
        p.additive = true;
        p.rotation = r1 * 6.28318f;
        break;
    }
    case AaaVfxPreset::EmberRiseDrift: {
        p.spriteKind = VfxSpriteKind::EmberMote;
        p.position = worldPosition + Vec3{(r1 - 0.5f) * 0.85f, 0.10f + r2 * 0.55f, (r3 - 0.5f) * 0.85f};
        p.velocity = {(r2 - 0.5f) * 0.32f, 0.55f + r3 * 0.85f, (r1 - 0.5f) * 0.32f};
        p.lifetime = 1.15f + r2 * 0.95f;
        p.startSize = 0.10f * emissionScale;
        p.endSize = 0.04f * emissionScale;
        p.colorStart = {1.0f, 0.72f, 0.28f, 1.0f};
        p.colorEnd = {1.0f, 0.26f, 0.05f, 0.0f};
        p.additive = true;
        break;
    }
    case AaaVfxPreset::HealSparkleAura: {
        p.spriteKind = VfxSpriteKind::HealSparkle;
        const float rad = 0.22f + r2 * 0.42f;
        p.position = worldPosition + Vec3{std::cos(theta) * rad, 0.15f + r3 * 1.35f, std::sin(theta) * rad};
        p.velocity = {-std::sin(theta) * 0.28f, 0.72f + r2 * 0.52f, std::cos(theta) * 0.28f};
        p.lifetime = 1.05f + r3 * 0.55f;
        p.startSize = 0.20f * emissionScale;
        p.endSize = 0.34f * emissionScale;
        p.colorStart = {0.72f, 1.0f, 0.80f, 0.95f};
        p.colorEnd = {0.42f, 1.0f, 0.62f, 0.0f};
        p.additive = true;
        break;
    }
    case AaaVfxPreset::ElectricArcDischarge: {
        p.spriteKind = (r2 < 0.72f) ? VfxSpriteKind::ElectricArcZap : VfxSpriteKind::SciFiPlasmaFlipbook;
        p.position = worldPosition + Vec3{(r1 - 0.5f) * 0.75f, 0.45f + (r3 - 0.5f) * 0.75f, (r2 - 0.5f) * 0.40f};
        p.velocity = {(r1 - 0.5f) * 0.9f, (r3 - 0.5f) * 0.9f, 0.20f};
        p.lifetime = 0.16f + r2 * 0.22f;
        p.startSize = 0.55f * emissionScale;
        p.endSize = 0.80f * emissionScale;
        p.colorStart = {0.42f, 0.86f, 1.0f, 1.0f};
        p.colorEnd = {0.35f, 0.55f, 1.0f, 0.0f};
        p.additive = true;
        p.velocityStretch = true;
        break;
    }
    }

    p.rotation = r1 * 6.28318f;
    p.angularVel = (r2 - 0.5f) * 2.2f;
    particles_.push_back(p);
}

void FlipbookVfxEmitter::burst(int count) {
    for (int i = 0; i < count; ++i) {
        spawnSingleParticle(true);
        particles_.back().age = nextRand01(rng_) * particles_.back().lifetime * 0.72f;
    }
}

void FlipbookVfxEmitter::update(float dtSeconds, float elapsedSeconds) {
    if (!enabled) return;
    const float dt = clamp(dtSeconds, 0.0f, 0.05f);
    spawnAccum_ += dt * 34.0f;
    while (spawnAccum_ >= 1.0f && particles_.size() < 128u) {
        spawnAccum_ -= 1.0f;
        spawnSingleParticle(false);
    }

    for (std::size_t i = 0; i < particles_.size();) {
        auto& p = particles_[i];
        p.age += dt;
        if (p.age >= p.lifetime) {
            particles_[i] = particles_.back();
            particles_.pop_back();
            continue;
        }
        // Curl-like turbulence drift
        const float turbX = std::sin(p.position.y * 3.1f + elapsedSeconds * 2.7f) * turbulenceStrength * 0.35f;
        const float turbZ = std::cos(p.position.x * 2.9f - elapsedSeconds * 2.3f) * turbulenceStrength * 0.35f;
        p.position += (p.velocity + Vec3{turbX, 0.0f, turbZ}) * dt;
        p.rotation += p.angularVel * dt;
        ++i;
    }
}

MeshData FlipbookVfxEmitter::buildFallbackBillboardMesh(Vec3 cameraPos) const {
    MeshData m{};
    m.name = name;
    for (const auto& p : particles_) {
        const float t = saturate(p.age / std::max(0.01f, p.lifetime));
        const float sz = lerp(p.startSize, p.endSize, t) * 0.5f;
        const Vec3 toCam = normalize(cameraPos - p.position);
        const Vec3 right = normalize(cross(Vec3{0.0f, 1.0f, 0.0f}, toCam)) * sz;
        const Vec3 up = normalize(cross(toCam, right)) * sz;
        const Vec4 col{
            lerp(p.colorStart.x, p.colorEnd.x, t),
            lerp(p.colorStart.y, p.colorEnd.y, t),
            lerp(p.colorStart.z, p.colorEnd.z, t),
            lerp(p.colorStart.w, p.colorEnd.w, t)};
        const std::uint32_t base = static_cast<std::uint32_t>(m.vertices.size());
        const Vec3 corners[4] = {
            p.position - right - up,
            p.position + right - up,
            p.position + right + up,
            p.position - right + up};
        const float uvs[4][2] = {{0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f}};
        for (int c = 0; c < 4; ++c) {
            Vertex v{};
            v.position[0] = corners[c].x;
            v.position[1] = corners[c].y;
            v.position[2] = corners[c].z;
            v.normal[0] = toCam.x;
            v.normal[1] = toCam.y;
            v.normal[2] = toCam.z;
            v.uv[0] = uvs[c][0];
            v.uv[1] = uvs[c][1];
            v.color[0] = col.x;
            v.color[1] = col.y;
            v.color[2] = col.z;
            v.color[3] = col.w;
            m.vertices.push_back(v);
        }
        m.indices.insert(m.indices.end(), {base + 0u, base + 1u, base + 2u, base + 0u, base + 2u, base + 3u});
    }
    return m;
}

void FlipbookVfxEmitter::compositeFlipbookSpritesOnto(
    renderer::ImageRGBA8& targetImage,
    const Mat4& viewProj,
    Vec3 cameraPos,
    const VfxSpriteAtlasLibrary& library) const {
    if (!enabled || !library.isGenerated() || targetImage.width == 0u || targetImage.height == 0u) return;

    // Sort back-to-front so volumetric smoke behind fire/sparks composites naturally!
    std::vector<std::size_t> order(particles_.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return length(particles_[a].position - cameraPos) > length(particles_[b].position - cameraPos);
    });

    const float fw = static_cast<float>(targetImage.width);
    const float fh = static_cast<float>(targetImage.height);

    for (std::size_t idx : order) {
        const auto& p = particles_[idx];
        const Vec4 clip = viewProj * Vec4{p.position.x, p.position.y, p.position.z, 1.0f};
        if (clip.w <= 0.15f) continue;
        const float ndcX = clip.x / clip.w;
        const float ndcY = clip.y / clip.w;
        if (ndcX < -1.35f || ndcX > 1.35f || ndcY < -1.35f || ndcY > 1.35f) continue;

        const float t = saturate(p.age / std::max(0.01f, p.lifetime));
        const float worldSize = lerp(p.startSize, p.endSize, t);
        const float pxRadius = clamp((worldSize / clip.w) * fh * 0.72f, 3.0f, fh * 0.24f);
        const float cx = (ndcX * 0.5f + 0.5f) * fw;
        const float cy = (ndcY * 0.5f + 0.5f) * fh; // renderer screen-Y convention (row 0 = NDC -1 = top)

        const int minX = std::max(0, static_cast<int>(std::floor(cx - pxRadius)));
        const int maxX = std::min(static_cast<int>(targetImage.width) - 1, static_cast<int>(std::ceil(cx + pxRadius)));
        const int minY = std::max(0, static_cast<int>(std::floor(cy - pxRadius)));
        const int maxY = std::min(static_cast<int>(targetImage.height) - 1, static_cast<int>(std::ceil(cy + pxRadius)));

        const float cosR = std::cos(p.rotation);
        const float sinR = std::sin(p.rotation);
        const ImageData& sheet = library.atlas(p.spriteKind);
        const Vec3 tint{
            lerp(p.colorStart.x, p.colorEnd.x, t),
            lerp(p.colorStart.y, p.colorEnd.y, t),
            lerp(p.colorStart.z, p.colorEnd.z, t)};
        const float lifeAlpha = lerp(p.colorStart.w, p.colorEnd.w, t);

        for (int py = minY; py <= maxY; ++py) {
            const float dy = (static_cast<float>(py) - cy) / pxRadius;
            for (int px = minX; px <= maxX; ++px) {
                const float dx = (static_cast<float>(px) - cx) / pxRadius;
                if (dx * dx + dy * dy > 1.05f) continue;
                const float ru = (dx * cosR - dy * sinR) * 0.5f + 0.5f;
                const float rv = (dx * sinR + dy * cosR) * 0.5f + 0.5f;
                const Vec4 tex = VfxSpriteAtlasLibrary::sampleFlipbookFrame(sheet, {ru, rv}, t);
                const float a = tex.w * lifeAlpha;
                if (a <= 0.004f) continue;
                std::uint8_t* dst = &targetImage.pixels[(static_cast<std::size_t>(py) * targetImage.width + static_cast<std::size_t>(px)) * 4u];
                compositePixel(dst, {tex.x * tint.x, tex.y * tint.y, tex.z * tint.z}, a, p.additive);
            }
        }
    }
}

// ============================================================================
// Optical Sun Flare & Anamorphic Lens Ghosts
// ============================================================================
bool SunFlareSystem::renderOnto(
    renderer::ImageRGBA8& targetImage,
    const Mat4& viewMatrix,
    const Mat4& projMatrix,
    Vec3 cameraWorldPos,
    const SceneBVH* optionalOccluderBvh) const {
    if (!settings.enabled || settings.intensity <= 0.01f || targetImage.width == 0u || targetImage.height == 0u) {
        return false;
    }

    const Vec3 sunDir = normalize(settings.sunDirection);
    const Vec3 sunWorldPos = cameraWorldPos + sunDir * 120.0f;
    const Vec4 clip = (projMatrix * viewMatrix) * Vec4{sunWorldPos.x, sunWorldPos.y, sunWorldPos.z, 1.0f};
    if (clip.w <= 0.05f) {
        return false; // Sun is behind camera!
    }

    const float ndcX = clip.x / clip.w;
    const float ndcY = clip.y / clip.w;
    if (std::abs(ndcX) > 1.35f || std::abs(ndcY) > 1.35f) {
        return false;
    }

    // Smooth edge fade near viewport border + optional SceneBVH ray occlusion check!
    float visibility = saturate(1.25f - std::max(std::abs(ndcX), std::abs(ndcY)));
    if (optionalOccluderBvh != nullptr) {
        Ray sunRay{};
        sunRay.origin = cameraWorldPos + sunDir * 0.25f;
        sunRay.direction = sunDir;
        sunRay.tMax = 80.0f;
        if (optionalOccluderBvh->raycastClosest(sunRay).hit) {
            visibility *= 0.18f; // Soft atmospheric diffraction fringe around occluders
        }
    }
    if (visibility <= 0.02f) return false;

    const float fw = static_cast<float>(targetImage.width);
    const float fh = static_cast<float>(targetImage.height);
    const float sunPxX = (ndcX * 0.5f + 0.5f) * fw;
    const float sunPxY = (ndcY * 0.5f + 0.5f) * fh; // match SoftwareRenderer world->screen mapping
    const float centerX = fw * 0.5f;
    const float centerY = fh * 0.5f;

    // 1. Primary Solar Corona + 12-Ray Starburst + Horizontal Anamorphic Streak
    const float coronaR = fh * 0.28f;
    const int cMinY = std::max(0, static_cast<int>(sunPxY - coronaR));
    const int cMaxY = std::min(static_cast<int>(targetImage.height) - 1, static_cast<int>(sunPxY + coronaR));
    const int cMinX = std::max(0, static_cast<int>(sunPxX - fw * 0.42f));
    const int cMaxX = std::min(static_cast<int>(targetImage.width) - 1, static_cast<int>(sunPxX + fw * 0.42f));

    for (int py = cMinY; py <= cMaxY; ++py) {
        const float dy = (static_cast<float>(py) - sunPxY) / fh;
        for (int px = cMinX; px <= cMaxX; ++px) {
            const float dx = (static_cast<float>(px) - sunPxX) / fh;
            const float r = std::sqrt(dx * dx + dy * dy);
            const float ang = std::atan2(dy, dx);

            const float core = std::exp(-r * 16.0f) * 1.15f + std::exp(-r * 5.2f) * 0.34f;
            const float rays = std::pow(std::abs(std::cos(ang * settings.starburstRays * 0.5f + 0.35f)), 18.0f) *
                               std::exp(-r * 7.5f) * 0.55f;
            const float anamorphic = std::exp(-std::abs(dy) * 72.0f) * std::exp(-std::abs(dx) * 3.8f) * settings.anamorphicStreak;

            const float totalGlow = (core + rays) * settings.intensity * visibility;
            const float anaGlow = anamorphic * settings.intensity * visibility;
            if (totalGlow + anaGlow <= 0.004f) continue;

            const Vec3 col = settings.flareTint * totalGlow + settings.anamorphicTint * anaGlow;
            std::uint8_t* dst = &targetImage.pixels[(static_cast<std::size_t>(py) * targetImage.width + static_cast<std::size_t>(px)) * 4u];
            compositePixel(dst, col, 1.0f, true);
        }
    }

    // 2. 5 Chromatic Hexagonal Optical Lens Ghosts along the Sun -> Viewport Center Axis!
    struct GhostSpec {
        float axisScale;
        float radiusFrac;
        Vec3 tint;
        bool ringOnly;
    };
    const GhostSpec kGhosts[5] = {
        {-0.35f, 0.055f, {1.0f, 0.68f, 0.42f}, false},
        {-0.72f, 0.088f, {0.42f, 0.92f, 0.86f}, true},
        {-1.15f, 0.042f, {0.96f, 0.52f, 0.88f}, false},
        {-1.55f, 0.110f, {0.55f, 0.76f, 1.0f},  true},
        { 0.45f, 0.068f, {1.0f, 0.88f, 0.52f},  false},
    };

    const float axisDX = centerX - sunPxX;
    const float axisDY = centerY - sunPxY;

    for (const auto& g : kGhosts) {
        const float gx = centerX + axisDX * g.axisScale;
        const float gy = centerY + axisDY * g.axisScale;
        const float gr = fh * g.radiusFrac;
        const int minX = std::max(0, static_cast<int>(gx - gr));
        const int maxX = std::min(static_cast<int>(targetImage.width) - 1, static_cast<int>(gx + gr));
        const int minY = std::max(0, static_cast<int>(gy - gr));
        const int maxY = std::min(static_cast<int>(targetImage.height) - 1, static_cast<int>(gy + gr));

        for (int py = minY; py <= maxY; ++py) {
            const float ny = (static_cast<float>(py) - gy) / gr;
            for (int px = minX; px <= maxX; ++px) {
                const float nx = (static_cast<float>(px) - gx) / gr;
                // 6-blade hexagonal aperture SDF!
                const float a = std::atan2(nx, ny) + std::numbers::pi_v<float>;
                const float slice = std::numbers::pi_v<float> / 3.0f;
                const float hexDist = std::cos(std::floor(0.5f + a / slice) * slice - a) * std::sqrt(nx * nx + ny * ny);
                if (hexDist > 1.0f) continue;

                float w = 1.0f - smoothstep(0.78f, 1.0f, hexDist);
                if (g.ringOnly) {
                    w *= smoothstep(0.45f, 0.84f, hexDist);
                }
                const float alpha = w * settings.ghostIntensity * settings.intensity * visibility * 0.42f;
                if (alpha <= 0.003f) continue;
                std::uint8_t* dst = &targetImage.pixels[(static_cast<std::size_t>(py) * targetImage.width + static_cast<std::size_t>(px)) * 4u];
                compositePixel(dst, g.tint, alpha, true);
            }
        }
    }
    return true;
}

} // namespace sakura
