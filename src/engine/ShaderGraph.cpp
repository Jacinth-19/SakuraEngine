#include "sakura/engine/ShaderGraph.hpp"

#include "yaml-cpp/yaml.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <sstream>
#include <unordered_map>

namespace sakura {

namespace {

float hash2D(float x, float y) noexcept {
    const float h = std::sin(x * 127.1f + y * 311.7f) * 43758.5453f;
    return h - std::floor(h);
}

float valueNoise2D(Vec2 uv, float scale) noexcept {
    const float sx = uv.x * scale;
    const float sy = uv.y * scale;
    const float ix = std::floor(sx);
    const float iy = std::floor(sy);
    const float fx = sx - ix;
    const float fy = sy - iy;
    const float ux = fx * fx * (3.0f - 2.0f * fx);
    const float uy = fy * fy * (3.0f - 2.0f * fy);
    const float a = hash2D(ix, iy);
    const float b = hash2D(ix + 1.0f, iy);
    const float c = hash2D(ix, iy + 1.0f);
    const float d = hash2D(ix + 1.0f, iy + 1.0f);
    return lerp(lerp(a, b, ux), lerp(c, d, ux), uy);
}

float gradientNoiseFbm(Vec2 uv, float scale) noexcept {
    float sum = 0.0f;
    float amp = 0.5f;
    float freq = std::max(1.0f, scale);
    for (int i = 0; i < 4; ++i) {
        sum += amp * valueNoise2D(uv, freq);
        freq *= 2.02f;
        amp *= 0.5f;
    }
    return saturate(sum);
}

float voronoi2D(Vec2 uv, float scale, float* outEdgeDist = nullptr) noexcept {
    const float sx = uv.x * scale;
    const float sy = uv.y * scale;
    const float ix = std::floor(sx);
    const float iy = std::floor(sy);
    const float fx = sx - ix;
    const float fy = sy - iy;
    float f1 = 8.0f;
    float f2 = 8.0f;
    for (int oy = -1; oy <= 1; ++oy) {
        for (int ox = -1; ox <= 1; ++ox) {
            const float rx = static_cast<float>(ox) + hash2D(ix + ox, iy + oy) - fx;
            const float ry = static_cast<float>(oy) + hash2D(iy + oy + 19.0f, ix + ox + 7.0f) - fy;
            const float d = std::sqrt(rx * rx + ry * ry);
            if (d < f1) {
                f2 = f1;
                f1 = d;
            } else if (d < f2) {
                f2 = d;
            }
        }
    }
    if (outEdgeDist != nullptr) {
        *outEdgeDist = saturate(f2 - f1);
    }
    return saturate(f1);
}

Vec3 rgbToHsv(Vec3 c) noexcept {
    const float cMax = std::max({c.x, c.y, c.z});
    const float cMin = std::min({c.x, c.y, c.z});
    const float delta = cMax - cMin;
    float h = 0.0f;
    if (delta > 1.0e-5f) {
        if (cMax == c.x) h = std::fmod((c.y - c.z) / delta, 6.0f);
        else if (cMax == c.y) h = ((c.z - c.x) / delta) + 2.0f;
        else h = ((c.x - c.y) / delta) + 4.0f;
        h /= 6.0f;
        if (h < 0.0f) h += 1.0f;
    }
    const float s = (cMax <= 1.0e-5f) ? 0.0f : (delta / cMax);
    return {h, s, cMax};
}

Vec3 hsvToRgb(Vec3 hsv) noexcept {
    const float h = (hsv.x - std::floor(hsv.x)) * 6.0f;
    const float s = saturate(hsv.y);
    const float v = hsv.z;
    const float c = v * s;
    const float x = c * (1.0f - std::abs(std::fmod(h, 2.0f) - 1.0f));
    const float m = v - c;
    Vec3 rgb{0.0f, 0.0f, 0.0f};
    if (h < 1.0f) rgb = {c, x, 0.0f};
    else if (h < 2.0f) rgb = {x, c, 0.0f};
    else if (h < 3.0f) rgb = {0.0f, c, x};
    else if (h < 4.0f) rgb = {0.0f, x, c};
    else if (h < 5.0f) rgb = {x, 0.0f, c};
    else rgb = {c, 0.0f, x};
    return {rgb.x + m, rgb.y + m, rgb.z + m};
}

Vec4 sampleImageDataBilinear(const ImageData* img, Vec2 uv) noexcept {
    if (img == nullptr || img->width == 0u || img->height == 0u || img->pixels.empty()) {
        // Default procedural plasma/fire gradient fallback if no texture bound
        const float u = uv.x - std::floor(uv.x);
        const float v = uv.y - std::floor(uv.y);
        const float r = std::sqrt((u - 0.5f) * (u - 0.5f) + (v - 0.5f) * (v - 0.5f));
        const float core = saturate(1.0f - r * 2.1f);
        return {core * 1.0f, core * core * 0.68f, core * core * core * 0.35f, core};
    }
    const float u = uv.x - std::floor(uv.x);
    const float v = uv.y - std::floor(uv.y);
    const std::uint32_t x = std::min(img->width - 1u, static_cast<std::uint32_t>(u * static_cast<float>(img->width)));
    const std::uint32_t y = std::min(img->height - 1u, static_cast<std::uint32_t>(v * static_cast<float>(img->height)));
    const std::size_t idx = (static_cast<std::size_t>(y) * img->width + x) * 4u;
    return {
        static_cast<float>(img->pixels[idx + 0u]) / 255.0f,
        static_cast<float>(img->pixels[idx + 1u]) / 255.0f,
        static_cast<float>(img->pixels[idx + 2u]) / 255.0f,
        static_cast<float>(img->pixels[idx + 3u]) / 255.0f,
    };
}

} // namespace

const char* shaderNodeCategoryName(ShaderNodeCategory cat) noexcept {
    switch (cat) {
    case ShaderNodeCategory::InputGeometry:   return "Input / Geometry";
    case ShaderNodeCategory::InputBasicScene: return "Input / Basic & Scene";
    case ShaderNodeCategory::TextureAndUV:    return "UV & Texture2D";
    case ShaderNodeCategory::Artistic:        return "Artistic & Color";
    case ShaderNodeCategory::MathBasicRange:  return "Math / Basic & Range";
    case ShaderNodeCategory::MathVectorTrig:  return "Math / Vector & Wave";
    case ShaderNodeCategory::Procedural:      return "Procedural & Shapes";
    case ShaderNodeCategory::UtilityLogic:    return "Channel & Logic";
    case ShaderNodeCategory::AnimeStylized:   return "Anime & Stylized";
    case ShaderNodeCategory::MasterStack:     return "URP Master Stack";
    }
    return "Misc";
}

const std::vector<UrpNodeCatalogEntry>& ShaderGraph::allUrpNodeCatalog() {
    static const std::vector<UrpNodeCatalogEntry> kCatalog = {
        // 1. Input / Geometry
        {ShaderNodeType::PositionWorld,    ShaderNodeCategory::InputGeometry,   "Position (World)",      "World-space surface position (XYZ)"},
        {ShaderNodeType::NormalVector,     ShaderNodeCategory::InputGeometry,   "Normal Vector",         "World-space surface normal"},
        {ShaderNodeType::TangentVector,    ShaderNodeCategory::InputGeometry,   "Tangent Vector",        "Mesh tangent direction"},
        {ShaderNodeType::BitangentVector,  ShaderNodeCategory::InputGeometry,   "Bitangent Vector",      "Cross(Normal, Tangent) bitangent"},
        {ShaderNodeType::ViewDirection,    ShaderNodeCategory::InputGeometry,   "View Direction",        "Normalized vector toward camera"},
        {ShaderNodeType::ScreenPosition,   ShaderNodeCategory::InputGeometry,   "Screen Position",       "Normalized viewport coordinates [0..1]"},
        {ShaderNodeType::UV,               ShaderNodeCategory::InputGeometry,   "UV",                    "Mesh UV0 texture coordinates"},
        {ShaderNodeType::VertexColor,      ShaderNodeCategory::InputGeometry,   "Vertex Color",          "Mesh RGBA vertex color attribute"},

        // 2. Input / Basic & Scene
        {ShaderNodeType::BlackboardProperty,ShaderNodeCategory::InputBasicScene,"Blackboard Property",   "Reads an exposed Material property from the Blackboard"},
        {ShaderNodeType::FloatConst,       ShaderNodeCategory::InputBasicScene, "Float",                 "Constant or slider scalar value"},
        {ShaderNodeType::Vector2Const,     ShaderNodeCategory::InputBasicScene, "Vector 2",              "2D vector constant"},
        {ShaderNodeType::Vector3Const,     ShaderNodeCategory::InputBasicScene, "Vector 3",              "3D vector constant"},
        {ShaderNodeType::ColorConst,       ShaderNodeCategory::InputBasicScene, "Color",                 "HDR/sRGB RGBA color picker"},
        {ShaderNodeType::Time,             ShaderNodeCategory::InputBasicScene, "Time",                  "Scene elapsed time, SinTime & CosTime"},
        {ShaderNodeType::LightDirection,   ShaderNodeCategory::InputBasicScene, "Main Light Direction",  "Directional sun/moon unit vector"},
        {ShaderNodeType::CameraDepth,      ShaderNodeCategory::InputBasicScene, "Scene Depth",           "Linear eye-space depth for soft intersections"},
        {ShaderNodeType::FresnelEffect,    ShaderNodeCategory::InputBasicScene, "Fresnel Effect",        "URP pow(1 - saturate(dot(N, V)), Power)"},

        // 3. UV & Texture2D
        {ShaderNodeType::SampleTexture2D,  ShaderNodeCategory::TextureAndUV,    "Sample Texture 2D",     "Samples RGBA texture or sprite atlas"},
        {ShaderNodeType::TilingAndOffset,  ShaderNodeCategory::TextureAndUV,    "Tiling And Offset",     "Scales and pans UV coordinates"},
        {ShaderNodeType::RotateUV,         ShaderNodeCategory::TextureAndUV,    "Rotate",                "Rotates UV around center pivot"},
        {ShaderNodeType::PolarCoordinates, ShaderNodeCategory::TextureAndUV,    "Polar Coordinates",     "Converts Cartesian UV to radial/angle"},
        {ShaderNodeType::TwirlUV,          ShaderNodeCategory::TextureAndUV,    "Twirl",                 "Vortex spiral UV distortion"},
        {ShaderNodeType::RadialShearUV,    ShaderNodeCategory::TextureAndUV,    "Radial Shear",          "Pinch/shear UV warp"},
        {ShaderNodeType::FlipbookUV,       ShaderNodeCategory::TextureAndUV,    "Flipbook",              "Sub-UV sprite-sheet frame animator (Fire/Smoke/Plasma)"},

        // 4. Artistic & Color
        {ShaderNodeType::BlendColor,       ShaderNodeCategory::Artistic,        "Blend",                 "Screen / Overlay / Multiply color blend"},
        {ShaderNodeType::Contrast,         ShaderNodeCategory::Artistic,        "Contrast",              "Adjusts RGB midpoint contrast"},
        {ShaderNodeType::HueShift,         ShaderNodeCategory::Artistic,        "Hue",                   "Rotates color hue wheel [0..1]"},
        {ShaderNodeType::Saturation,       ShaderNodeCategory::Artistic,        "Saturation",            "Boosts or desaturates chroma"},
        {ShaderNodeType::ReplaceColor,     ShaderNodeCategory::Artistic,        "Replace Color",         "Replaces target color within fuzziness"},
        {ShaderNodeType::InvertColors,     ShaderNodeCategory::Artistic,        "Invert Colors",         "1.0 - RGB color inversion"},
        {ShaderNodeType::ColorRamp,        ShaderNodeCategory::Artistic,        "Color Ramp / Blackbody","Maps [0..1] scalar across a 3-stop gradient"},

        // 5. Math / Basic & Range
        {ShaderNodeType::Add,              ShaderNodeCategory::MathBasicRange,  "Add",                   "A + B"},
        {ShaderNodeType::Subtract,         ShaderNodeCategory::MathBasicRange,  "Subtract",              "A - B"},
        {ShaderNodeType::Multiply,         ShaderNodeCategory::MathBasicRange,  "Multiply",              "A * B"},
        {ShaderNodeType::Divide,           ShaderNodeCategory::MathBasicRange,  "Divide",                "Safe A / B"},
        {ShaderNodeType::Power,            ShaderNodeCategory::MathBasicRange,  "Power",                 "pow(max(A, 0), B)"},
        {ShaderNodeType::SquareRoot,       ShaderNodeCategory::MathBasicRange,  "Square Root",           "sqrt(max(In, 0))"},
        {ShaderNodeType::OneMinus,         ShaderNodeCategory::MathBasicRange,  "One Minus",             "1.0 - In"},
        {ShaderNodeType::SaturateNode,     ShaderNodeCategory::MathBasicRange,  "Saturate",              "Clamps value into [0..1]"},
        {ShaderNodeType::ClampNode,        ShaderNodeCategory::MathBasicRange,  "Clamp",                 "clamp(In, Min, Max)"},
        {ShaderNodeType::Lerp,             ShaderNodeCategory::MathBasicRange,  "Lerp",                  "Linear interpolation mix(A, B, T)"},
        {ShaderNodeType::SmoothstepNode,   ShaderNodeCategory::MathBasicRange,  "Smoothstep",            "Hermite smooth threshold"},
        {ShaderNodeType::StepNode,         ShaderNodeCategory::MathBasicRange,  "Step",                  "Hard cutoff (In >= Edge ? 1 : 0)"},
        {ShaderNodeType::FractionNode,     ShaderNodeCategory::MathBasicRange,  "Fraction",              "fract(In) repeating sawtooth"},
        {ShaderNodeType::Posterize,        ShaderNodeCategory::MathBasicRange,  "Posterize",             "Quantizes values into N cel bands"},
        {ShaderNodeType::RemapNode,        ShaderNodeCategory::MathBasicRange,  "Remap",                 "Linearly remaps [InMin..InMax] -> [OutMin..OutMax]"},

        // 6. Math / Vector & Wave
        {ShaderNodeType::SineWave,         ShaderNodeCategory::MathVectorTrig,  "Sine",                  "sin(In)"},
        {ShaderNodeType::CosineWave,       ShaderNodeCategory::MathVectorTrig,  "Cosine",                "cos(In)"},
        {ShaderNodeType::Dot,              ShaderNodeCategory::MathVectorTrig,  "Dot Product",           "dot(A, B)"},
        {ShaderNodeType::CrossProduct,     ShaderNodeCategory::MathVectorTrig,  "Cross Product",         "cross(A, B)"},
        {ShaderNodeType::NormalizeVec,     ShaderNodeCategory::MathVectorTrig,  "Normalize",             "normalize(In)"},

        // 7. Procedural & Shapes
        {ShaderNodeType::SimpleNoise,      ShaderNodeCategory::Procedural,      "Simple Noise",          "Value noise at UV * Scale"},
        {ShaderNodeType::GradientNoise,    ShaderNodeCategory::Procedural,      "Gradient Noise (FBM)",  "4-octave fractal Perlin/value noise"},
        {ShaderNodeType::VoronoiNoise,     ShaderNodeCategory::Procedural,      "Voronoi / Cellular",    "Animated cellular crystals & hex edges"},
        {ShaderNodeType::Checkerboard,     ShaderNodeCategory::Procedural,      "Checkerboard",          "Procedural two-color UV grid"},
        {ShaderNodeType::RoundedRectangle, ShaderNodeCategory::Procedural,      "Rounded Rectangle",     "2D SDF rounded box mask"},
        {ShaderNodeType::EllipseShape,     ShaderNodeCategory::Procedural,      "Ellipse",               "2D SDF smooth circle/ellipse"},
        {ShaderNodeType::PolygonHexShape,  ShaderNodeCategory::Procedural,      "Polygon / Sci-Fi Hex",  "N-sided regular polygon / sci-fi hex cell"},

        // 8. Utility / Channel / Logic
        {ShaderNodeType::SplitChannels,    ShaderNodeCategory::UtilityLogic,    "Split",                 "Splits RGBA vector into R, G, B, A"},
        {ShaderNodeType::CombineChannels,  ShaderNodeCategory::UtilityLogic,    "Combine",               "Combines R, G, B into Vec3/Vec4"},
        {ShaderNodeType::BranchIf,         ShaderNodeCategory::UtilityLogic,    "Branch",                "Predicate ? True : False"},

        // 9. Anime & Stylized
        {ShaderNodeType::ToonRampStep,     ShaderNodeCategory::AnimeStylized,   "Cel Toon Ramp",         "Sharp/soft anime NdotL ramp"},
        {ShaderNodeType::WickedCartoonSSS, ShaderNodeCategory::AnimeStylized,   "Cartoon 2-Stage SSS",   "Warm subsurface skin wrap"},
        {ShaderNodeType::SdfFaceShadow,    ShaderNodeCategory::AnimeStylized,   "Anime Face SDF Shadow", "2D topology distance-field shadow"},
        {ShaderNodeType::KajiyaHairSpecular,ShaderNodeCategory::AnimeStylized,  "Kajiya-Kay Angel Ring", "Anisotropic dual-shift hair sheen"},
        {ShaderNodeType::FresnelRim,       ShaderNodeCategory::AnimeStylized,   "Anime Rim Light",       "Quantized crisp silhouette rim"},
        {ShaderNodeType::HalftoneScreentone,ShaderNodeCategory::AnimeStylized,  "Manga Screentone",      "Screen/UV halftone dot pattern"},

        // 10. Unity URP Master Stack Outputs
        {ShaderNodeType::URPLitMaster,     ShaderNodeCategory::MasterStack,     "URP Lit Master Stack",  "Unity URP Lit Vertex + Fragment Master Stack"},
        {ShaderNodeType::URPUnlitMaster,   ShaderNodeCategory::MasterStack,     "URP Unlit Master Stack","Emissive/VFX Unlit Master Stack"},
        {ShaderNodeType::SciFiHologramMaster,ShaderNodeCategory::MasterStack,   "Sci-Fi Hologram Master","Scanline + Fresnel + Alpha Clip Hologram Stack"},
        {ShaderNodeType::SunFlareGlare,      ShaderNodeCategory::Artistic,      "Sun Flare Glare",       "Optical sun-flare core + 6-point starburst + anamorphic streak (screen space)"},
        {ShaderNodeType::AnimeToonMaster,  ShaderNodeCategory::MasterStack,     "Anime MToon Master",    "Stylized Toon + Rim + Outline Master"},
        {ShaderNodeType::PBRMaster,        ShaderNodeCategory::MasterStack,     "PBR Surface Master",    "Metallic/Roughness PBR Master"},
    };
    return kCatalog;
}

ShaderNodeCategory ShaderGraph::categoryOf(ShaderNodeType type) noexcept {
    for (const auto& entry : allUrpNodeCatalog()) {
        if (entry.type == type) return entry.category;
    }
    return ShaderNodeCategory::MathBasicRange;
}

std::uint32_t ShaderGraph::addBlackboardProperty(const ShaderBlackboardProperty& prop) {
    blackboard.push_back(prop);
    return static_cast<std::uint32_t>(blackboard.size() - 1u);
}

const ShaderBlackboardProperty* ShaderGraph::findBlackboardProperty(const std::string& nameOrRef) const noexcept {
    for (const auto& p : blackboard) {
        if (p.referenceName == nameOrRef || p.name == nameOrRef) return &p;
    }
    return nullptr;
}

bool ShaderGraph::removeNode(std::uint32_t nodeId) {
    links_.erase(std::remove_if(links_.begin(), links_.end(), [&](const ShaderLink& l) {
        return l.fromNode == nodeId || l.toNode == nodeId;
    }), links_.end());
    const auto oldCount = nodes_.size();
    nodes_.erase(std::remove_if(nodes_.begin(), nodes_.end(), [&](const ShaderNode& n) {
        return n.id == nodeId;
    }), nodes_.end());
    return nodes_.size() != oldCount;
}

std::uint32_t ShaderGraph::addNode(ShaderNodeType type, float x, float y, const std::string& customTitle) {
    ShaderNode n;
    n.id = nextId_++;
    n.type = type;
    n.posX = x;
    n.posY = y;

    auto inPin = [&](const char* nm, ShaderPinType pt, Vec4 def = {0.0f, 0.0f, 0.0f, 1.0f}) {
        n.inputs.push_back(ShaderPin{nextId_++, nm, pt, false, def});
    };
    auto outPin = [&](const char* nm, ShaderPinType pt) {
        n.outputs.push_back(ShaderPin{nextId_++, nm, pt, true, {}});
    };

    switch (type) {
    case ShaderNodeType::UV:
        n.title = "UV";
        outPin("UV", ShaderPinType::Vec2);
        break;
    case ShaderNodeType::PositionWorld:
        n.title = "Position (World)";
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::NormalVector:
        n.title = "Normal Vector";
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::TangentVector:
        n.title = "Tangent Vector";
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::BitangentVector:
        n.title = "Bitangent Vector";
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::ViewDirection:
        n.title = "View Direction";
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::ScreenPosition:
        n.title = "Screen Position";
        outPin("Out", ShaderPinType::Vec2);
        break;
    case ShaderNodeType::VertexColor:
        n.title = "Vertex Color";
        outPin("RGBA", ShaderPinType::Vec4);
        break;
    case ShaderNodeType::LightDirection:
        n.title = "Main Light Dir";
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::CameraDepth:
        n.title = "Scene Depth";
        outPin("Depth", ShaderPinType::Float);
        break;
    case ShaderNodeType::Time:
        n.title = "Time";
        outPin("Time", ShaderPinType::Float);
        outPin("SinTime", ShaderPinType::Float);
        outPin("CosTime", ShaderPinType::Float);
        break;
    case ShaderNodeType::BlackboardProperty:
        n.title = "Property: _BaseColor";
        n.stringParam = "_BaseColor";
        n.param0 = {0.25f, 0.88f, 1.0f, 1.0f};
        outPin("Value", ShaderPinType::Vec4);
        break;
    case ShaderNodeType::FloatConst:
        n.title = "Float";
        n.param0 = {0.5f, 0.0f, 0.0f, 0.0f};
        outPin("Out", ShaderPinType::Float);
        break;
    case ShaderNodeType::Vector2Const:
        n.title = "Vector 2";
        n.param0 = {1.0f, 1.0f, 0.0f, 0.0f};
        outPin("Out", ShaderPinType::Vec2);
        break;
    case ShaderNodeType::Vector3Const:
        n.title = "Vector 3";
        n.param0 = {0.0f, 1.0f, 0.0f, 0.0f};
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::ColorConst:
        n.title = "Color";
        n.param0 = {1.0f, 0.80f, 0.72f, 1.0f};
        outPin("RGBA", ShaderPinType::Vec4);
        break;
    case ShaderNodeType::FresnelEffect:
        n.title = "Fresnel Effect";
        n.param0 = {3.2f, 0.0f, 0.0f, 0.0f};
        inPin("Normal", ShaderPinType::Vec3, {0.0f, 0.0f, 1.0f, 1.0f});
        inPin("ViewDir", ShaderPinType::Vec3, {0.0f, 0.0f, 1.0f, 1.0f});
        inPin("Power", ShaderPinType::Float, {3.2f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Float);
        break;

    // UV & Texture2D
    case ShaderNodeType::SampleTexture2D:
        n.title = "Sample Texture 2D";
        n.stringParam = "assets/textures/vfx/vfx_fire_flipbook.png";
        inPin("UV", ShaderPinType::Vec2, {0.5f, 0.5f, 0.0f, 1.0f});
        outPin("RGBA", ShaderPinType::Vec4);
        outPin("Alpha", ShaderPinType::Float);
        break;
    case ShaderNodeType::TilingAndOffset:
        n.title = "Tiling And Offset";
        n.param0 = {1.0f, 1.0f, 0.0f, 0.0f}; // tileXY, offsetXY
        inPin("UV", ShaderPinType::Vec2);
        inPin("Tiling", ShaderPinType::Vec2, {1.0f, 1.0f, 0.0f, 1.0f});
        inPin("Offset", ShaderPinType::Vec2, {0.0f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec2);
        break;
    case ShaderNodeType::RotateUV:
        n.title = "Rotate UV";
        inPin("UV", ShaderPinType::Vec2);
        inPin("Center", ShaderPinType::Vec2, {0.5f, 0.5f, 0.0f, 1.0f});
        inPin("Rotation", ShaderPinType::Float, {0.0f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec2);
        break;
    case ShaderNodeType::PolarCoordinates:
        n.title = "Polar Coordinates";
        inPin("UV", ShaderPinType::Vec2);
        inPin("RadialScale", ShaderPinType::Float, {1.0f, 0.0f, 0.0f, 1.0f});
        inPin("LengthScale", ShaderPinType::Float, {1.0f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec2);
        break;
    case ShaderNodeType::TwirlUV:
        n.title = "Twirl";
        n.param0 = {6.0f, 0.0f, 0.0f, 0.0f};
        inPin("UV", ShaderPinType::Vec2);
        inPin("Strength", ShaderPinType::Float, {6.0f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec2);
        break;
    case ShaderNodeType::RadialShearUV:
        n.title = "Radial Shear";
        inPin("UV", ShaderPinType::Vec2);
        inPin("Strength", ShaderPinType::Vec2, {1.5f, 1.5f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec2);
        break;
    case ShaderNodeType::FlipbookUV:
        n.title = "Flipbook (4x4 Sprite Sheet)";
        n.param0 = {4.0f, 4.0f, 16.0f, 0.0f}; // cols, rows, fps
        inPin("UV", ShaderPinType::Vec2);
        inPin("TileIndex", ShaderPinType::Float, {0.0f, 0.0f, 0.0f, 1.0f});
        outPin("OutUV", ShaderPinType::Vec2);
        break;

    // Artistic
    case ShaderNodeType::BlendColor:
        n.title = "Blend (Screen/Overlay)";
        n.param0 = {0.0f, 1.0f, 0.0f, 0.0f}; // mode 0=Screen, 1=Overlay, opacity
        inPin("Base", ShaderPinType::Vec3);
        inPin("Blend", ShaderPinType::Vec3);
        inPin("Opacity", ShaderPinType::Float, {1.0f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::Contrast:
        n.title = "Contrast";
        inPin("In", ShaderPinType::Vec3);
        inPin("Contrast", ShaderPinType::Float, {1.35f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::HueShift:
        n.title = "Hue";
        inPin("In", ShaderPinType::Vec3);
        inPin("Offset", ShaderPinType::Float, {0.15f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::Saturation:
        n.title = "Saturation";
        inPin("In", ShaderPinType::Vec3);
        inPin("Saturation", ShaderPinType::Float, {1.25f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::ReplaceColor:
        n.title = "Replace Color";
        n.param0 = {1.0f, 0.0f, 1.0f, 0.25f}; // target RGB + range
        inPin("In", ShaderPinType::Vec3);
        inPin("To", ShaderPinType::Vec3, {0.2f, 0.9f, 1.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::InvertColors:
        n.title = "Invert Colors";
        inPin("In", ShaderPinType::Vec3);
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::ColorRamp:
        n.title = "Color Ramp (Blackbody)";
        n.param0 = {0.18f, 0.04f, 0.08f, 1.0f}; // dark stop
        n.param1 = {1.00f, 0.68f, 0.18f, 1.0f}; // bright stop
        inPin("Factor", ShaderPinType::Float, {0.5f, 0.0f, 0.0f, 1.0f});
        outPin("RGB", ShaderPinType::Vec3);
        break;

    // Math
    case ShaderNodeType::Add:
        n.title = "Add";
        inPin("A", ShaderPinType::Vec3);
        inPin("B", ShaderPinType::Vec3);
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::Subtract:
        n.title = "Subtract";
        inPin("A", ShaderPinType::Vec3);
        inPin("B", ShaderPinType::Vec3);
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::Multiply:
        n.title = "Multiply";
        inPin("A", ShaderPinType::Vec3, {1.0f, 1.0f, 1.0f, 1.0f});
        inPin("B", ShaderPinType::Vec3, {1.0f, 1.0f, 1.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::Divide:
        n.title = "Divide";
        inPin("A", ShaderPinType::Vec3, {1.0f, 1.0f, 1.0f, 1.0f});
        inPin("B", ShaderPinType::Vec3, {1.0f, 1.0f, 1.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::Power:
        n.title = "Power";
        inPin("A", ShaderPinType::Vec3, {0.5f, 0.5f, 0.5f, 1.0f});
        inPin("B", ShaderPinType::Float, {2.0f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::SquareRoot:
        n.title = "Square Root";
        inPin("In", ShaderPinType::Float, {0.5f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Float);
        break;
    case ShaderNodeType::OneMinus:
        n.title = "One Minus";
        inPin("In", ShaderPinType::Vec3);
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::SaturateNode:
        n.title = "Saturate";
        inPin("In", ShaderPinType::Vec3);
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::ClampNode:
        n.title = "Clamp";
        inPin("In", ShaderPinType::Vec3);
        inPin("Min", ShaderPinType::Float, {0.0f, 0.0f, 0.0f, 1.0f});
        inPin("Max", ShaderPinType::Float, {1.0f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::Lerp:
        n.title = "Lerp";
        inPin("A", ShaderPinType::Vec3, {0.82f, 0.50f, 0.48f, 1.0f});
        inPin("B", ShaderPinType::Vec3, {1.0f, 0.82f, 0.74f, 1.0f});
        inPin("T", ShaderPinType::Float, {0.5f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::SmoothstepNode:
        n.title = "Smoothstep";
        inPin("Edge1", ShaderPinType::Float, {0.2f, 0.0f, 0.0f, 1.0f});
        inPin("Edge2", ShaderPinType::Float, {0.8f, 0.0f, 0.0f, 1.0f});
        inPin("In", ShaderPinType::Float, {0.5f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Float);
        break;
    case ShaderNodeType::StepNode:
        n.title = "Step";
        inPin("Edge", ShaderPinType::Float, {0.5f, 0.0f, 0.0f, 1.0f});
        inPin("In", ShaderPinType::Float, {0.6f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Float);
        break;
    case ShaderNodeType::FractionNode:
        n.title = "Fraction";
        inPin("In", ShaderPinType::Vec3);
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::Posterize:
        n.title = "Posterize";
        inPin("In", ShaderPinType::Vec3);
        inPin("Steps", ShaderPinType::Float, {4.0f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::RemapNode:
        n.title = "Remap";
        n.param0 = {-1.0f, 1.0f, 0.0f, 1.0f};
        inPin("In", ShaderPinType::Float);
        outPin("Out", ShaderPinType::Float);
        break;
    case ShaderNodeType::SineWave:
        n.title = "Sine";
        inPin("In", ShaderPinType::Float);
        outPin("Out", ShaderPinType::Float);
        break;
    case ShaderNodeType::CosineWave:
        n.title = "Cosine";
        inPin("In", ShaderPinType::Float);
        outPin("Out", ShaderPinType::Float);
        break;
    case ShaderNodeType::Dot:
        n.title = "Dot Product";
        inPin("A", ShaderPinType::Vec3);
        inPin("B", ShaderPinType::Vec3);
        outPin("Out", ShaderPinType::Float);
        break;
    case ShaderNodeType::CrossProduct:
        n.title = "Cross Product";
        inPin("A", ShaderPinType::Vec3);
        inPin("B", ShaderPinType::Vec3);
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::NormalizeVec:
        n.title = "Normalize";
        inPin("In", ShaderPinType::Vec3, {0.0f, 1.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec3);
        break;

    // Procedural & Shapes
    case ShaderNodeType::SimpleNoise:
        n.title = "Simple Noise";
        n.param0 = {12.0f, 0.0f, 0.0f, 0.0f};
        inPin("UV", ShaderPinType::Vec2);
        inPin("Scale", ShaderPinType::Float, {12.0f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Float);
        break;
    case ShaderNodeType::GradientNoise:
        n.title = "Gradient Noise (FBM)";
        n.param0 = {8.0f, 0.0f, 0.0f, 0.0f};
        inPin("UV", ShaderPinType::Vec2);
        inPin("Scale", ShaderPinType::Float, {8.0f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Float);
        break;
    case ShaderNodeType::VoronoiNoise:
        n.title = "Voronoi";
        n.param0 = {6.0f, 1.0f, 0.0f, 0.0f};
        inPin("UV", ShaderPinType::Vec2);
        outPin("Cell", ShaderPinType::Float);
        outPin("Edge", ShaderPinType::Float);
        break;
    case ShaderNodeType::Checkerboard:
        n.title = "Checkerboard";
        n.param0 = {8.0f, 8.0f, 0.0f, 0.0f};
        inPin("UV", ShaderPinType::Vec2);
        inPin("ColorA", ShaderPinType::Vec3, {0.12f, 0.14f, 0.20f, 1.0f});
        inPin("ColorB", ShaderPinType::Vec3, {0.86f, 0.90f, 0.98f, 1.0f});
        outPin("Out", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::RoundedRectangle:
        n.title = "Rounded Rectangle";
        inPin("UV", ShaderPinType::Vec2);
        inPin("Width", ShaderPinType::Float, {0.72f, 0.0f, 0.0f, 1.0f});
        inPin("Height", ShaderPinType::Float, {0.72f, 0.0f, 0.0f, 1.0f});
        inPin("Radius", ShaderPinType::Float, {0.14f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Float);
        break;
    case ShaderNodeType::EllipseShape:
        n.title = "Ellipse";
        inPin("UV", ShaderPinType::Vec2);
        inPin("Width", ShaderPinType::Float, {0.75f, 0.0f, 0.0f, 1.0f});
        inPin("Height", ShaderPinType::Float, {0.75f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Float);
        break;
    case ShaderNodeType::PolygonHexShape:
        n.title = "Polygon (Sci-Fi Hex)";
        n.param0 = {6.0f, 0.68f, 0.0f, 0.0f}; // sides=6, radius
        inPin("UV", ShaderPinType::Vec2);
        inPin("Sides", ShaderPinType::Float, {6.0f, 0.0f, 0.0f, 1.0f});
        inPin("Radius", ShaderPinType::Float, {0.68f, 0.0f, 0.0f, 1.0f});
        outPin("Fill", ShaderPinType::Float);
        outPin("Ring", ShaderPinType::Float);
        break;

    // Channel & Logic
    case ShaderNodeType::SplitChannels:
        n.title = "Split";
        inPin("In", ShaderPinType::Vec4);
        outPin("R", ShaderPinType::Float);
        outPin("G", ShaderPinType::Float);
        outPin("B", ShaderPinType::Float);
        outPin("A", ShaderPinType::Float);
        break;
    case ShaderNodeType::CombineChannels:
        n.title = "Combine";
        inPin("R", ShaderPinType::Float);
        inPin("G", ShaderPinType::Float);
        inPin("B", ShaderPinType::Float);
        inPin("A", ShaderPinType::Float, {1.0f, 0.0f, 0.0f, 1.0f});
        outPin("RGBA", ShaderPinType::Vec4);
        break;
    case ShaderNodeType::BranchIf:
        n.title = "Branch";
        inPin("Predicate", ShaderPinType::Float, {1.0f, 0.0f, 0.0f, 1.0f});
        inPin("True", ShaderPinType::Vec3, {1.0f, 1.0f, 1.0f, 1.0f});
        inPin("False", ShaderPinType::Vec3, {0.0f, 0.0f, 0.0f, 1.0f});
        outPin("Out", ShaderPinType::Vec3);
        break;

    // Anime & Stylized
    case ShaderNodeType::ToonRampStep:
        n.title = "Cel Toon Ramp";
        n.param0 = {0.02f, 0.06f, 0.0f, 0.0f};
        inPin("NdotL", ShaderPinType::Float);
        outPin("Ramp", ShaderPinType::Float);
        break;
    case ShaderNodeType::WickedCartoonSSS:
        n.title = "Cartoon 2-Stage SSS";
        n.param0 = {1.0f, 0.58f, 0.56f, 0.50f};
        inPin("Normal", ShaderPinType::Vec3);
        inPin("LightDir", ShaderPinType::Vec3);
        outPin("SSS Ramp", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::SdfFaceShadow:
        n.title = "Anime Face SDF Shadow";
        n.param0 = {0.055f, 0.0f, 0.0f, 0.0f};
        inPin("UV", ShaderPinType::Vec2);
        inPin("LightDir", ShaderPinType::Vec3);
        outPin("Mask", ShaderPinType::Float);
        break;
    case ShaderNodeType::KajiyaHairSpecular:
        n.title = "Kajiya-Kay Angel Ring";
        n.param0 = {-0.18f, 0.24f, 64.0f, 1.0f};
        n.param1 = {0.52f, 0.78f, 1.0f, 1.0f};
        inPin("Normal", ShaderPinType::Vec3);
        inPin("ViewDir", ShaderPinType::Vec3);
        inPin("LightDir", ShaderPinType::Vec3);
        outPin("SpecRGB", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::FresnelRim:
        n.title = "Anime Rim Light";
        n.param0 = {0.96f, 0.62f, 0.84f, 2.8f};
        inPin("Normal", ShaderPinType::Vec3);
        inPin("ViewDir", ShaderPinType::Vec3);
        outPin("RimRGB", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::HalftoneScreentone:
        n.title = "Manga Halftone Dots";
        n.param0 = {24.0f, 0.45f, 0.0f, 0.0f};
        inPin("UV", ShaderPinType::Vec2);
        inPin("Shade", ShaderPinType::Float, {0.5f, 0.0f, 0.0f, 1.0f});
        outPin("Tone", ShaderPinType::Float);
        break;

    // Master Stacks
    case ShaderNodeType::AnimeToonMaster:
        n.title = "Anime MToon Master";
        inPin("BaseColor", ShaderPinType::Vec3, {1.0f, 0.80f, 0.72f, 1.0f});
        inPin("ShadeRamp", ShaderPinType::Vec3, {1.0f, 1.0f, 1.0f, 1.0f});
        inPin("EmissiveRim", ShaderPinType::Vec3, {0.0f, 0.0f, 0.0f, 1.0f});
        inPin("OutlineWidth", ShaderPinType::Float, {0.0085f, 0.0f, 0.0f, 1.0f});
        break;
    case ShaderNodeType::PBRMaster:
        n.title = "PBR Surface Master";
        inPin("Albedo", ShaderPinType::Vec3, {0.85f, 0.85f, 0.90f, 1.0f});
        inPin("Roughness", ShaderPinType::Float, {0.35f, 0.0f, 0.0f, 1.0f});
        inPin("Metallic", ShaderPinType::Float, {0.0f, 0.0f, 0.0f, 1.0f});
        inPin("Emissive", ShaderPinType::Vec3, {0.0f, 0.0f, 0.0f, 1.0f});
        break;
    case ShaderNodeType::URPLitMaster:
        n.title = "URP Lit Master Stack";
        inPin("Base Color", ShaderPinType::Vec3, {0.82f, 0.85f, 0.92f, 1.0f});
        inPin("Metallic", ShaderPinType::Float, {0.1f, 0.0f, 0.0f, 1.0f});
        inPin("Smoothness", ShaderPinType::Float, {0.65f, 0.0f, 0.0f, 1.0f});
        inPin("Emission", ShaderPinType::Vec3, {0.0f, 0.0f, 0.0f, 1.0f});
        inPin("Ambient Occlusion", ShaderPinType::Float, {1.0f, 0.0f, 0.0f, 1.0f});
        inPin("Alpha", ShaderPinType::Float, {1.0f, 0.0f, 0.0f, 1.0f});
        inPin("Alpha Clip", ShaderPinType::Float, {0.0f, 0.0f, 0.0f, 1.0f});
        break;
    case ShaderNodeType::URPUnlitMaster:
        n.title = "URP Unlit Master Stack";
        inPin("Base Color", ShaderPinType::Vec3, {1.0f, 0.65f, 0.25f, 1.0f});
        inPin("Emission", ShaderPinType::Vec3, {0.0f, 0.0f, 0.0f, 1.0f});
        inPin("Alpha", ShaderPinType::Float, {1.0f, 0.0f, 0.0f, 1.0f});
        inPin("Alpha Clip", ShaderPinType::Float, {0.05f, 0.0f, 0.0f, 1.0f});
        break;
    case ShaderNodeType::SciFiHologramMaster:
        n.title = "Sci-Fi Hologram Master";
        inPin("Holo Tint", ShaderPinType::Vec3, {0.14f, 0.92f, 1.0f, 1.0f});
        inPin("Scanline / Grid", ShaderPinType::Float, {0.85f, 0.0f, 0.0f, 1.0f});
        inPin("Rim Glow", ShaderPinType::Vec3, {0.95f, 0.28f, 0.92f, 1.0f});
        inPin("Alpha", ShaderPinType::Float, {0.82f, 0.0f, 0.0f, 1.0f});
        break;
    case ShaderNodeType::SunFlareGlare:
        n.title = "Sun Flare Glare";
        n.param0 = {1.0f, 0.86f, 0.62f, 1.0f}; // flare tint
        inPin("Intensity", ShaderPinType::Float, {0.90f, 0.0f, 0.0f, 1.0f});
        outPin("Glare", ShaderPinType::Vec3);
        break;
    }

    if (!customTitle.empty()) {
        n.title = customTitle;
    }
    nodes_.push_back(std::move(n));
    return nodes_.back().id;
}

bool ShaderGraph::isMasterNodeType(ShaderNodeType type) noexcept {
    switch (type) {
    case ShaderNodeType::AnimeToonMaster:
    case ShaderNodeType::PBRMaster:
    case ShaderNodeType::URPLitMaster:
    case ShaderNodeType::URPUnlitMaster:
    case ShaderNodeType::SciFiHologramMaster:
        return true;
    default:
        return false;
    }
}

bool ShaderGraph::hasIncomingLink(std::uint32_t toNode, std::size_t toPinIdx) const noexcept {
    const ShaderNode* dst = findNode(toNode);
    if (dst == nullptr || toPinIdx >= dst->inputs.size()) return false;
    const std::uint32_t pinId = dst->inputs[toPinIdx].id;
    for (const ShaderLink& l : links_) {
        if (l.toNode == toNode && l.toPin == pinId) return true;
    }
    return false;
}

std::uint32_t ShaderGraph::incomingSourceNode(std::uint32_t toNode, std::size_t toPinIdx) const noexcept {
    const ShaderNode* dst = findNode(toNode);
    if (dst == nullptr || toPinIdx >= dst->inputs.size()) return 0u;
    const std::uint32_t pinId = dst->inputs[toPinIdx].id;
    for (const ShaderLink& l : links_) {
        if (l.toNode == toNode && l.toPin == pinId) return l.fromNode;
    }
    return 0u;
}

bool ShaderGraph::retargetInput(std::uint32_t toNode, std::size_t toPinIdx,
                                std::uint32_t newFromNode, std::size_t newFromPinIdx) {
    // Unity Shader Graph "retargeting": dropping a wire onto an occupied input replaces the old
    // source instead of silently stacking a second link on the same slot.
    const ShaderNode* dst = findNode(toNode);
    if (dst == nullptr || toPinIdx >= dst->inputs.size()) return false;
    const ShaderNode* src = findNode(newFromNode);
    if (src == nullptr || newFromPinIdx >= src->outputs.size()) return false;

    const std::uint32_t pinId = dst->inputs[toPinIdx].id;
    const std::vector<ShaderLink> before = links_;
    links_.erase(std::remove_if(links_.begin(), links_.end(),
                                [&](const ShaderLink& l) { return l.toNode == toNode && l.toPin == pinId; }),
                 links_.end());
    links_.push_back(ShaderLink{nextId_++, newFromNode, src->outputs[newFromPinIdx].id, toNode, pinId});

    std::vector<std::uint32_t> order;
    if (!topologicalSort(order)) {
        links_ = before; // revert on cycle
        return false;
    }
    return true;
}

std::uint32_t ShaderGraph::addMasterInput(std::uint32_t masterNodeId, const std::string& pinName,
                                          ShaderPinType type, Vec4 defaultValue) {
    // Unity "Add Input" on the master stack: grows the master node with a fresh input slot.
    for (ShaderNode& n : nodes_) {
        if (n.id != masterNodeId) continue;
        if (!isMasterNodeType(n.type)) return 0u;
        n.inputs.push_back(ShaderPin{nextId_++, pinName.empty() ? ("Input " + std::to_string(n.inputs.size())) : pinName,
                                     type, false, defaultValue});
        return n.inputs.back().id;
    }
    return 0u;
}

std::uint32_t ShaderGraph::addMasterOutput(std::uint32_t masterNodeId, const std::string& pinName, ShaderPinType type) {
    for (ShaderNode& n : nodes_) {
        if (n.id != masterNodeId) continue;
        if (!isMasterNodeType(n.type)) return 0u;
        n.outputs.push_back(ShaderPin{nextId_++, pinName.empty() ? "Out" : pinName, type, true, {}});
        return n.outputs.back().id;
    }
    return 0u;
}

const ShaderNode* ShaderGraph::findNode(std::uint32_t id) const noexcept {
    for (const ShaderNode& n : nodes_) {
        if (n.id == id) return &n;
    }
    return nullptr;
}

bool ShaderGraph::connect(std::uint32_t fromNode, std::uint32_t fromPinIdx, std::uint32_t toNode, std::uint32_t toPinIdx) {
    if (fromNode == toNode) {
        return false;
    }
    const ShaderNode* src = findNode(fromNode);
    const ShaderNode* dst = findNode(toNode);
    if (src == nullptr || dst == nullptr ||
        fromPinIdx >= src->outputs.size() || toPinIdx >= dst->inputs.size()) {
        return false;
    }

    disconnectTo(toNode, dst->inputs[toPinIdx].id);
    links_.push_back(ShaderLink{nextId_++, fromNode, src->outputs[fromPinIdx].id, toNode, dst->inputs[toPinIdx].id});

    std::vector<std::uint32_t> order;
    if (!topologicalSort(order)) {
        links_.pop_back();
        return false;
    }
    return true;
}

bool ShaderGraph::disconnectTo(std::uint32_t toNode, std::uint32_t toPinId) {
    const auto oldSize = links_.size();
    links_.erase(std::remove_if(links_.begin(), links_.end(), [&](const ShaderLink& l) {
        return l.toNode == toNode && l.toPin == toPinId;
    }), links_.end());
    return links_.size() != oldSize;
}

bool ShaderGraph::topologicalSort(std::vector<std::uint32_t>& sortedNodeIds) const {
    sortedNodeIds.clear();
    std::unordered_map<std::uint32_t, int> inDegree;
    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> adj;

    for (const ShaderNode& n : nodes_) {
        inDegree[n.id] = 0;
    }
    for (const ShaderLink& l : links_) {
        adj[l.fromNode].push_back(l.toNode);
        inDegree[l.toNode]++;
    }

    std::vector<std::uint32_t> queue;
    for (const ShaderNode& n : nodes_) {
        if (inDegree[n.id] == 0) {
            queue.push_back(n.id);
        }
    }

    std::size_t head = 0u;
    while (head < queue.size()) {
        const std::uint32_t u = queue[head++];
        sortedNodeIds.push_back(u);
        for (std::uint32_t v : adj[u]) {
            if (--inDegree[v] == 0) {
                queue.push_back(v);
            }
        }
    }
    return sortedNodeIds.size() == nodes_.size();
}

Vec4 ShaderGraph::evaluateSurface(const ShaderEvalContext& ctx) const {
    std::vector<std::uint32_t> order;
    if (!topologicalSort(order) || order.empty()) {
        return {1.0f, 0.0f, 1.0f, 1.0f};
    }

    // Map per-output-pin values (keyed by output pin id) AND primary node value!
    std::unordered_map<std::uint32_t, Vec4> pinValues;

    auto readInput = [&](const ShaderNode& node, std::size_t inputIdx) -> Vec4 {
        if (inputIdx >= node.inputs.size()) return {0.0f, 0.0f, 0.0f, 1.0f};
        const std::uint32_t targetPinId = node.inputs[inputIdx].id;
        for (const ShaderLink& l : links_) {
            if (l.toNode == node.id && l.toPin == targetPinId) {
                auto it = pinValues.find(l.fromPin);
                if (it != pinValues.end()) return it->second;
            }
        }
        return node.inputs[inputIdx].defaultValue;
    };

    auto writeOut = [&](const ShaderNode& n, std::size_t outIdx, Vec4 v) {
        if (outIdx < n.outputs.size()) {
            pinValues[n.outputs[outIdx].id] = v;
        }
    };

    Vec4 finalSurface{0.85f, 0.72f, 0.80f, 1.0f};

    for (std::uint32_t nid : order) {
        const ShaderNode* np = findNode(nid);
        if (np == nullptr) continue;
        const ShaderNode& n = *np;
        Vec4 out{0.0f, 0.0f, 0.0f, 1.0f};

        switch (n.type) {
        case ShaderNodeType::UV:
            out = {ctx.uv.x, ctx.uv.y, 0.0f, 1.0f};
            writeOut(n, 0, out);
            break;
        case ShaderNodeType::PositionWorld:
            out = {ctx.worldPos.x, ctx.worldPos.y, ctx.worldPos.z, 1.0f};
            writeOut(n, 0, out);
            break;
        case ShaderNodeType::NormalVector:
            out = {ctx.normal.x, ctx.normal.y, ctx.normal.z, 1.0f};
            writeOut(n, 0, out);
            break;
        case ShaderNodeType::TangentVector:
            out = {ctx.tangent.x, ctx.tangent.y, ctx.tangent.z, 1.0f};
            writeOut(n, 0, out);
            break;
        case ShaderNodeType::BitangentVector: {
            const Vec3 b = normalize(cross(ctx.normal, ctx.tangent));
            out = {b.x, b.y, b.z, 1.0f};
            writeOut(n, 0, out);
            break;
        }
        case ShaderNodeType::ViewDirection:
            out = {ctx.viewDir.x, ctx.viewDir.y, ctx.viewDir.z, 1.0f};
            writeOut(n, 0, out);
            break;
        case ShaderNodeType::ScreenPosition:
            out = {ctx.screenUV.x, ctx.screenUV.y, 0.0f, 1.0f};
            writeOut(n, 0, out);
            break;
        case ShaderNodeType::VertexColor:
            out = ctx.vertexColor;
            writeOut(n, 0, out);
            break;
        case ShaderNodeType::LightDirection:
            out = {ctx.lightDir.x, ctx.lightDir.y, ctx.lightDir.z, 1.0f};
            writeOut(n, 0, out);
            break;
        case ShaderNodeType::CameraDepth:
            out = {ctx.sceneDepth, ctx.sceneDepth, ctx.sceneDepth, 1.0f};
            writeOut(n, 0, out);
            break;
        case ShaderNodeType::Time: {
            const float st = std::sin(ctx.time);
            const float ct = std::cos(ctx.time);
            writeOut(n, 0, {ctx.time, ctx.time, ctx.time, 1.0f});
            writeOut(n, 1, {st, st, st, 1.0f});
            writeOut(n, 2, {ct, ct, ct, 1.0f});
            break;
        }
        case ShaderNodeType::BlackboardProperty: {
            Vec4 val = n.param0;
            if (const auto* bp = findBlackboardProperty(n.stringParam)) {
                val = bp->value;
            }
            if (ctx.materialOverrides != nullptr) {
                const auto it = ctx.materialOverrides->find(n.stringParam);
                if (it != ctx.materialOverrides->end()) val = it->second;
            }
            writeOut(n, 0, val);
            break;
        }
        case ShaderNodeType::FloatConst:
            writeOut(n, 0, {n.param0.x, n.param0.x, n.param0.x, 1.0f});
            break;
        case ShaderNodeType::Vector2Const:
            writeOut(n, 0, {n.param0.x, n.param0.y, 0.0f, 1.0f});
            break;
        case ShaderNodeType::Vector3Const:
            writeOut(n, 0, {n.param0.x, n.param0.y, n.param0.z, 1.0f});
            break;
        case ShaderNodeType::ColorConst:
            writeOut(n, 0, n.param0);
            break;
        case ShaderNodeType::FresnelEffect: {
            const Vec4 nv = readInput(n, 0);
            const Vec4 vv = readInput(n, 1);
            const float p = std::max(0.15f, readInput(n, 2).x > 0.0f ? readInput(n, 2).x : n.param0.x);
            const float ndv = saturate(nv.x * vv.x + nv.y * vv.y + nv.z * vv.z);
            const float f = std::pow(1.0f - ndv, p);
            writeOut(n, 0, {f, f, f, 1.0f});
            break;
        }
        case ShaderNodeType::SampleTexture2D: {
            const Vec4 uv = readInput(n, 0);
            const Vec4 tex = sampleImageDataBilinear(ctx.boundSpriteAtlas, {uv.x, uv.y});
            writeOut(n, 0, tex);
            writeOut(n, 1, {tex.w, tex.w, tex.w, 1.0f});
            break;
        }
        case ShaderNodeType::TilingAndOffset: {
            const Vec4 uv = readInput(n, 0);
            const Vec4 tl = readInput(n, 1);
            const Vec4 of = readInput(n, 2);
            writeOut(n, 0, {uv.x * tl.x + of.x, uv.y * tl.y + of.y, 0.0f, 1.0f});
            break;
        }
        case ShaderNodeType::RotateUV: {
            const Vec4 uv = readInput(n, 0);
            const Vec4 ctr = readInput(n, 1);
            const float ang = readInput(n, 2).x;
            const float dx = uv.x - ctr.x;
            const float dy = uv.y - ctr.y;
            const float c = std::cos(ang);
            const float s = std::sin(ang);
            writeOut(n, 0, {ctr.x + dx * c - dy * s, ctr.y + dx * s + dy * c, 0.0f, 1.0f});
            break;
        }
        case ShaderNodeType::PolarCoordinates: {
            const Vec4 uv = readInput(n, 0);
            const float rs = readInput(n, 1).x;
            const float ls = readInput(n, 2).x;
            const float dx = uv.x - 0.5f;
            const float dy = uv.y - 0.5f;
            const float radius = std::sqrt(dx * dx + dy * dy) * 2.0f * rs;
            const float angle = (std::atan2(dy, dx) / (2.0f * std::numbers::pi_v<float>) + 0.5f) * ls;
            writeOut(n, 0, {radius, angle, 0.0f, 1.0f});
            break;
        }
        case ShaderNodeType::TwirlUV: {
            const Vec4 uv = readInput(n, 0);
            const float str = readInput(n, 1).x;
            const float dx = uv.x - 0.5f;
            const float dy = uv.y - 0.5f;
            const float ang = str * std::sqrt(dx * dx + dy * dy);
            const float c = std::cos(ang);
            const float s = std::sin(ang);
            writeOut(n, 0, {0.5f + dx * c - dy * s, 0.5f + dx * s + dy * c, 0.0f, 1.0f});
            break;
        }
        case ShaderNodeType::RadialShearUV: {
            const Vec4 uv = readInput(n, 0);
            const Vec4 str = readInput(n, 1);
            const float dx = uv.x - 0.5f;
            const float dy = uv.y - 0.5f;
            const float r2 = dx * dx + dy * dy;
            writeOut(n, 0, {uv.x - dy * str.x * r2, uv.y + dx * str.y * r2, 0.0f, 1.0f});
            break;
        }
        case ShaderNodeType::FlipbookUV: {
            const Vec4 uv = readInput(n, 0);
            const float cols = std::max(1.0f, n.param0.x);
            const float rows = std::max(1.0f, n.param0.y);
            const float fps = n.param0.z;
            const float tile = std::floor(readInput(n, 1).x + ctx.time * fps);
            const float total = cols * rows;
            const float idx = std::fmod(std::max(0.0f, tile), total);
            const float col = std::fmod(idx, cols);
            const float row = std::floor(idx / cols);
            const float su = (saturate(uv.x) + col) / cols;
            const float sv = (saturate(uv.y) + row) / rows;
            writeOut(n, 0, {su, sv, 0.0f, 1.0f});
            break;
        }
        case ShaderNodeType::BlendColor: {
            const Vec4 a = readInput(n, 0);
            const Vec4 b = readInput(n, 1);
            const float op = saturate(readInput(n, 2).x);
            // Screen blend
            const Vec3 scr{1.0f - (1.0f - saturate(a.x)) * (1.0f - saturate(b.x)),
                           1.0f - (1.0f - saturate(a.y)) * (1.0f - saturate(b.y)),
                           1.0f - (1.0f - saturate(a.z)) * (1.0f - saturate(b.z))};
            writeOut(n, 0, {lerp(a.x, scr.x, op), lerp(a.y, scr.y, op), lerp(a.z, scr.z, op), 1.0f});
            break;
        }
        case ShaderNodeType::Contrast: {
            const Vec4 c = readInput(n, 0);
            const float k = readInput(n, 1).x;
            writeOut(n, 0, {(c.x - 0.5f) * k + 0.5f, (c.y - 0.5f) * k + 0.5f, (c.z - 0.5f) * k + 0.5f, 1.0f});
            break;
        }
        case ShaderNodeType::HueShift: {
            const Vec4 c = readInput(n, 0);
            const float sh = readInput(n, 1).x;
            Vec3 hsv = rgbToHsv({c.x, c.y, c.z});
            hsv.x += sh;
            const Vec3 rgb = hsvToRgb(hsv);
            writeOut(n, 0, {rgb.x, rgb.y, rgb.z, 1.0f});
            break;
        }
        case ShaderNodeType::Saturation: {
            const Vec4 c = readInput(n, 0);
            const float sat = readInput(n, 1).x;
            const float luma = c.x * 0.2126f + c.y * 0.7152f + c.z * 0.0722f;
            writeOut(n, 0, {lerp(luma, c.x, sat), lerp(luma, c.y, sat), lerp(luma, c.z, sat), 1.0f});
            break;
        }
        case ShaderNodeType::ReplaceColor: {
            const Vec4 c = readInput(n, 0);
            const Vec4 to = readInput(n, 1);
            const float dist = length(Vec3{c.x - n.param0.x, c.y - n.param0.y, c.z - n.param0.z});
            const float m = 1.0f - saturate(dist / std::max(0.02f, n.param0.w));
            writeOut(n, 0, {lerp(c.x, to.x, m), lerp(c.y, to.y, m), lerp(c.z, to.z, m), 1.0f});
            break;
        }
        case ShaderNodeType::InvertColors: {
            const Vec4 c = readInput(n, 0);
            writeOut(n, 0, {1.0f - c.x, 1.0f - c.y, 1.0f - c.z, 1.0f});
            break;
        }
        case ShaderNodeType::ColorRamp: {
            const float t = saturate(readInput(n, 0).x);
            // Rich 3-stop blackbody / artistic ramp (dark -> mid ember -> hot core)
            const Vec3 c0{n.param0.x, n.param0.y, n.param0.z};
            const Vec3 c2{n.param1.x, n.param1.y, n.param1.z};
            const Vec3 c1 = mix(c0, c2, 0.55f) * 1.18f;
            const Vec3 res = (t < 0.5f) ? mix(c0, c1, t * 2.0f) : mix(c1, c2, (t - 0.5f) * 2.0f);
            writeOut(n, 0, {res.x, res.y, res.z, 1.0f});
            break;
        }
        case ShaderNodeType::Add: {
            const Vec4 a = readInput(n, 0);
            const Vec4 b = readInput(n, 1);
            writeOut(n, 0, {a.x + b.x, a.y + b.y, a.z + b.z, 1.0f});
            break;
        }
        case ShaderNodeType::Subtract: {
            const Vec4 a = readInput(n, 0);
            const Vec4 b = readInput(n, 1);
            writeOut(n, 0, {a.x - b.x, a.y - b.y, a.z - b.z, 1.0f});
            break;
        }
        case ShaderNodeType::Multiply: {
            const Vec4 a = readInput(n, 0);
            const Vec4 b = readInput(n, 1);
            writeOut(n, 0, {a.x * b.x, a.y * b.y, a.z * b.z, 1.0f});
            break;
        }
        case ShaderNodeType::Divide: {
            const Vec4 a = readInput(n, 0);
            const Vec4 b = readInput(n, 1);
            auto sd = [](float x, float y) { return x / (std::abs(y) < 1.0e-5f ? 1.0e-5f : y); };
            writeOut(n, 0, {sd(a.x, b.x), sd(a.y, b.y), sd(a.z, b.z), 1.0f});
            break;
        }
        case ShaderNodeType::Power: {
            const Vec4 a = readInput(n, 0);
            const float e = std::max(0.05f, readInput(n, 1).x);
            writeOut(n, 0, {std::pow(std::max(0.0f, a.x), e), std::pow(std::max(0.0f, a.y), e), std::pow(std::max(0.0f, a.z), e), 1.0f});
            break;
        }
        case ShaderNodeType::SquareRoot: {
            const float v = std::sqrt(std::max(0.0f, readInput(n, 0).x));
            writeOut(n, 0, {v, v, v, 1.0f});
            break;
        }
        case ShaderNodeType::OneMinus: {
            const Vec4 a = readInput(n, 0);
            writeOut(n, 0, {1.0f - a.x, 1.0f - a.y, 1.0f - a.z, 1.0f});
            break;
        }
        case ShaderNodeType::SaturateNode: {
            const Vec4 a = readInput(n, 0);
            writeOut(n, 0, {saturate(a.x), saturate(a.y), saturate(a.z), 1.0f});
            break;
        }
        case ShaderNodeType::ClampNode: {
            const Vec4 a = readInput(n, 0);
            const float lo = readInput(n, 1).x;
            const float hi = std::max(lo, readInput(n, 2).x);
            writeOut(n, 0, {clamp(a.x, lo, hi), clamp(a.y, lo, hi), clamp(a.z, lo, hi), 1.0f});
            break;
        }
        case ShaderNodeType::Lerp: {
            const Vec4 a = readInput(n, 0);
            const Vec4 b = readInput(n, 1);
            const float t = saturate(readInput(n, 2).x);
            writeOut(n, 0, {lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t), 1.0f});
            break;
        }
        case ShaderNodeType::SmoothstepNode: {
            const float e1 = readInput(n, 0).x;
            const float e2 = readInput(n, 1).x;
            const float v = smoothstep(e1, e2, readInput(n, 2).x);
            writeOut(n, 0, {v, v, v, 1.0f});
            break;
        }
        case ShaderNodeType::StepNode: {
            const float edge = readInput(n, 0).x;
            const float v = (readInput(n, 1).x >= edge) ? 1.0f : 0.0f;
            writeOut(n, 0, {v, v, v, 1.0f});
            break;
        }
        case ShaderNodeType::FractionNode: {
            const Vec4 a = readInput(n, 0);
            writeOut(n, 0, {a.x - std::floor(a.x), a.y - std::floor(a.y), a.z - std::floor(a.z), 1.0f});
            break;
        }
        case ShaderNodeType::Posterize: {
            const Vec4 a = readInput(n, 0);
            const float st = std::max(2.0f, readInput(n, 1).x);
            writeOut(n, 0, {std::floor(a.x * st) / st, std::floor(a.y * st) / st, std::floor(a.z * st) / st, 1.0f});
            break;
        }
        case ShaderNodeType::RemapNode: {
            const float v = readInput(n, 0).x;
            const float t = (v - n.param0.x) / std::max(1.0e-5f, n.param0.y - n.param0.x);
            const float r = lerp(n.param0.z, n.param0.w, t);
            writeOut(n, 0, {r, r, r, 1.0f});
            break;
        }
        case ShaderNodeType::SineWave: {
            const float s = std::sin(readInput(n, 0).x);
            writeOut(n, 0, {s, s, s, 1.0f});
            break;
        }
        case ShaderNodeType::CosineWave: {
            const float c = std::cos(readInput(n, 0).x);
            writeOut(n, 0, {c, c, c, 1.0f});
            break;
        }
        case ShaderNodeType::Dot: {
            const Vec4 a = readInput(n, 0);
            const Vec4 b = readInput(n, 1);
            const float d = a.x * b.x + a.y * b.y + a.z * b.z;
            writeOut(n, 0, {d, d, d, 1.0f});
            break;
        }
        case ShaderNodeType::CrossProduct: {
            const Vec4 a = readInput(n, 0);
            const Vec4 b = readInput(n, 1);
            const Vec3 cr = cross(Vec3{a.x, a.y, a.z}, Vec3{b.x, b.y, b.z});
            writeOut(n, 0, {cr.x, cr.y, cr.z, 1.0f});
            break;
        }
        case ShaderNodeType::NormalizeVec: {
            const Vec4 a = readInput(n, 0);
            const Vec3 nr = normalize(Vec3{a.x, a.y, a.z});
            writeOut(n, 0, {nr.x, nr.y, nr.z, 1.0f});
            break;
        }
        case ShaderNodeType::SimpleNoise: {
            const Vec4 uv = readInput(n, 0);
            const float sc = std::max(1.0f, readInput(n, 1).x);
            const float v = valueNoise2D({uv.x, uv.y}, sc);
            writeOut(n, 0, {v, v, v, 1.0f});
            break;
        }
        case ShaderNodeType::GradientNoise: {
            const Vec4 uv = readInput(n, 0);
            const float sc = std::max(1.0f, readInput(n, 1).x);
            const float v = gradientNoiseFbm({uv.x, uv.y}, sc);
            writeOut(n, 0, {v, v, v, 1.0f});
            break;
        }
        case ShaderNodeType::VoronoiNoise: {
            const Vec4 uv = readInput(n, 0);
            float edgeDist = 0.0f;
            const float c = voronoi2D({uv.x + ctx.time * 0.12f, uv.y - ctx.time * 0.08f}, std::max(n.param0.x, 1.0f), &edgeDist);
            const float edgeLine = 1.0f - smoothstep(0.02f, 0.12f, edgeDist);
            writeOut(n, 0, {c, c, c, 1.0f});
            writeOut(n, 1, {edgeLine, edgeLine, edgeLine, 1.0f});
            break;
        }
        case ShaderNodeType::Checkerboard: {
            const Vec4 uv = readInput(n, 0);
            const Vec4 ca = readInput(n, 1);
            const Vec4 cb = readInput(n, 2);
            const int cx = static_cast<int>(std::floor(uv.x * std::max(1.0f, n.param0.x)));
            const int cy = static_cast<int>(std::floor(uv.y * std::max(1.0f, n.param0.y)));
            writeOut(n, 0, (((cx + cy) & 1) == 0) ? ca : cb);
            break;
        }
        case ShaderNodeType::RoundedRectangle: {
            const Vec4 uv = readInput(n, 0);
            const float w = readInput(n, 1).x * 0.5f;
            const float h = readInput(n, 2).x * 0.5f;
            const float r = std::min({w, h, readInput(n, 3).x});
            const float qx = std::abs(uv.x - 0.5f) - (w - r);
            const float qy = std::abs(uv.y - 0.5f) - (h - r);
            const float dist = std::sqrt(std::max(qx, 0.0f) * std::max(qx, 0.0f) + std::max(qy, 0.0f) * std::max(qy, 0.0f)) +
                               std::min(std::max(qx, qy), 0.0f) - r;
            const float fill = 1.0f - smoothstep(-0.01f, 0.01f, dist);
            writeOut(n, 0, {fill, fill, fill, 1.0f});
            break;
        }
        case ShaderNodeType::EllipseShape: {
            const Vec4 uv = readInput(n, 0);
            const float w = std::max(0.02f, readInput(n, 1).x * 0.5f);
            const float h = std::max(0.02f, readInput(n, 2).x * 0.5f);
            const float nx = (uv.x - 0.5f) / w;
            const float ny = (uv.y - 0.5f) / h;
            const float fill = 1.0f - smoothstep(0.96f, 1.02f, std::sqrt(nx * nx + ny * ny));
            writeOut(n, 0, {fill, fill, fill, 1.0f});
            break;
        }
        case ShaderNodeType::PolygonHexShape: {
            const Vec4 uv = readInput(n, 0);
            const float sides = std::max(3.0f, readInput(n, 1).x);
            const float rad = std::max(0.05f, readInput(n, 2).x * 0.5f);
            const float px = uv.x - 0.5f;
            const float py = uv.y - 0.5f;
            const float a = std::atan2(px, py) + std::numbers::pi_v<float>;
            const float slice = 2.0f * std::numbers::pi_v<float> / sides;
            const float d = std::cos(std::floor(0.5f + a / slice) * slice - a) * std::sqrt(px * px + py * py);
            const float fill = 1.0f - smoothstep(rad - 0.015f, rad + 0.015f, d);
            const float ring = fill * smoothstep(rad - 0.06f, rad - 0.02f, d);
            writeOut(n, 0, {fill, fill, fill, 1.0f});
            writeOut(n, 1, {ring, ring, ring, 1.0f});
            break;
        }
        case ShaderNodeType::SplitChannels: {
            const Vec4 v = readInput(n, 0);
            writeOut(n, 0, {v.x, v.x, v.x, 1.0f});
            writeOut(n, 1, {v.y, v.y, v.y, 1.0f});
            writeOut(n, 2, {v.z, v.z, v.z, 1.0f});
            writeOut(n, 3, {v.w, v.w, v.w, 1.0f});
            break;
        }
        case ShaderNodeType::CombineChannels: {
            const float r = readInput(n, 0).x;
            const float g = readInput(n, 1).x;
            const float b = readInput(n, 2).x;
            const float a = readInput(n, 3).x;
            writeOut(n, 0, {r, g, b, a});
            break;
        }
        case ShaderNodeType::BranchIf: {
            const float pred = readInput(n, 0).x;
            writeOut(n, 0, (pred > 0.5f) ? readInput(n, 1) : readInput(n, 2));
            break;
        }
        case ShaderNodeType::ToonRampStep: {
            const float ndl = readInput(n, 0).x;
            const float r = smoothstep(n.param0.x, n.param0.y, ndl);
            writeOut(n, 0, {r, r, r, 1.0f});
            break;
        }
        case ShaderNodeType::WickedCartoonSSS: {
            const Vec4 nv = readInput(n, 0);
            const Vec4 lv = readInput(n, 1);
            const Vec3 N = normalize(Vec3{nv.x, nv.y, nv.z});
            const Vec3 L = normalize(Vec3{lv.x, lv.y, lv.z});
            const float wrap = clamp(n.param0.w, 0.0f, 0.95f);
            float sssBand = (dot(N, L) + wrap) / (1.0f + wrap);
            sssBand = smoothstep(0.005f, 0.055f, sssBand);
            const Vec3 sssCol{n.param0.x, n.param0.y, n.param0.z};
            const Vec3 tinted{
                (sssBand + sssCol.x * 0.42f) / (1.0f + sssCol.x * 0.42f),
                (sssBand + sssCol.y * 0.42f) / (1.0f + sssCol.y * 0.42f),
                (sssBand + sssCol.z * 0.42f) / (1.0f + sssCol.z * 0.42f)};
            writeOut(n, 0, {tinted.x, tinted.y, tinted.z, 1.0f});
            break;
        }
        case ShaderNodeType::SdfFaceShadow: {
            const Vec4 uv = readInput(n, 0);
            const Vec4 lv = readInput(n, 1);
            const float uCentered = uv.x * 2.0f - 1.0f;
            const float vCentered = uv.y * 2.0f - 1.0f;
            const float mirroredU = (lv.x >= 0.0f) ? uCentered : -uCentered;
            const float sdf = saturate(0.52f + 0.36f * mirroredU + 0.14f * std::cos(vCentered * 2.4f));
            const float thresh = 1.0f - saturate(lv.z * 0.5f + 0.5f);
            const float m = smoothstep(thresh - n.param0.x, thresh + n.param0.x, sdf);
            writeOut(n, 0, {m, m, m, 1.0f});
            break;
        }
        case ShaderNodeType::KajiyaHairSpecular: {
            const Vec4 nv = readInput(n, 0);
            const Vec4 vv = readInput(n, 1);
            const Vec4 lv = readInput(n, 2);
            const Vec3 N = normalize(Vec3{nv.x, nv.y, nv.z});
            const Vec3 V = normalize(Vec3{vv.x, vv.y, vv.z});
            const Vec3 L = normalize(Vec3{lv.x, lv.y, lv.z});
            const Vec3 H = normalize(V + L);
            const Vec3 bitan = normalize(cross(N, ctx.tangent));
            const Vec3 T1 = normalize(bitan + N * n.param0.x);
            const Vec3 T2 = normalize(bitan + N * n.param0.y);
            const float th1 = dot(T1, H);
            const float th2 = dot(T2, H);
            const float s1 = std::pow(std::sqrt(std::max(0.0f, 1.0f - th1 * th1)), std::max(n.param0.z, 4.0f));
            const float s2 = std::pow(std::sqrt(std::max(0.0f, 1.0f - th2 * th2)), std::max(n.param0.z * 0.45f, 4.0f));
            const float band1 = smoothstep(0.65f, 0.88f, s1) * 0.55f;
            const float band2 = smoothstep(0.55f, 0.85f, s2) * 0.42f;
            writeOut(n, 0, {band1 + band2 * n.param1.x, band1 + band2 * n.param1.y, band1 + band2 * n.param1.z, 1.0f});
            break;
        }
        case ShaderNodeType::FresnelRim: {
            const Vec4 nv = readInput(n, 0);
            const Vec4 vv = readInput(n, 1);
            const float ndv = saturate(nv.x * vv.x + nv.y * vv.y + nv.z * vv.z);
            const float rim = std::pow(1.0f - ndv, std::max(n.param0.w, 0.5f));
            const float qRim = smoothstep(0.42f, 0.68f, rim);
            writeOut(n, 0, {n.param0.x * qRim, n.param0.y * qRim, n.param0.z * qRim, 1.0f});
            break;
        }
        case ShaderNodeType::HalftoneScreentone: {
            const Vec4 uv = readInput(n, 0);
            const float shade = saturate(readInput(n, 1).x);
            const float freq = std::max(4.0f, n.param0.x);
            const float gx = std::sin(uv.x * freq * 3.14159f) * std::sin(uv.y * freq * 3.14159f);
            const float dots = (shade + gx * 0.35f) > n.param0.y ? 1.0f : 0.45f;
            writeOut(n, 0, {dots, dots, dots, 1.0f});
            break;
        }
        case ShaderNodeType::AnimeToonMaster: {
            const Vec4 base = readInput(n, 0);
            const Vec4 ramp = readInput(n, 1);
            const Vec4 emi  = readInput(n, 2);
            finalSurface = {
                saturate(base.x * ramp.x + emi.x),
                saturate(base.y * ramp.y + emi.y),
                saturate(base.z * ramp.z + emi.z),
                1.0f};
            break;
        }
        case ShaderNodeType::PBRMaster: {
            const Vec4 alb = readInput(n, 0);
            const float rough = saturate(readInput(n, 1).x);
            const float metal = saturate(readInput(n, 2).x);
            const Vec4 emi = readInput(n, 3);
            const float ndl = std::max(0.18f, dot(ctx.normal, ctx.lightDir));
            const Vec3 H = normalize(ctx.viewDir + ctx.lightDir);
            const float spec = std::pow(std::max(0.0f, dot(ctx.normal, H)), lerp(128.0f, 8.0f, rough)) * (0.25f + 0.75f * metal);
            finalSurface = {
                saturate(alb.x * ndl + spec + emi.x),
                saturate(alb.y * ndl + spec + emi.y),
                saturate(alb.z * ndl + spec + emi.z),
                1.0f};
            break;
        }
        case ShaderNodeType::URPLitMaster: {
            const Vec4 alb = readInput(n, 0);
            const float metal = saturate(readInput(n, 1).x);
            const float smooth = saturate(readInput(n, 2).x);
            const Vec4 emi = readInput(n, 3);
            const float ao = saturate(readInput(n, 4).x);
            const float alpha = saturate(readInput(n, 5).x);
            const float clipTh = readInput(n, 6).x;
            const float ndl = std::max(0.16f, dot(ctx.normal, ctx.lightDir)) * ao;
            const Vec3 H = normalize(ctx.viewDir + ctx.lightDir);
            const float spec = std::pow(std::max(0.0f, dot(ctx.normal, H)), lerp(10.0f, 140.0f, smooth)) * (0.2f + 0.8f * metal);
            const float visAlpha = (alpha < clipTh) ? 0.0f : alpha;
            finalSurface = {
                saturate(alb.x * ndl + spec + emi.x),
                saturate(alb.y * ndl + spec + emi.y),
                saturate(alb.z * ndl + spec + emi.z),
                visAlpha};
            break;
        }
        case ShaderNodeType::URPUnlitMaster: {
            const Vec4 base = readInput(n, 0);
            const Vec4 emi  = readInput(n, 1);
            const float alpha = saturate(readInput(n, 2).x);
            const float clipTh = readInput(n, 3).x;
            finalSurface = {
                saturate(base.x + emi.x),
                saturate(base.y + emi.y),
                saturate(base.z + emi.z),
                (alpha < clipTh) ? 0.0f : alpha};
            break;
        }
        case ShaderNodeType::SunFlareGlare: {
            // Screen-space optical glare: hot core + 6-point starburst + anamorphic streak.
            const float intensity = readInput(n, 0).x;
            const float dx = ctx.screenUV.x - 0.5f;
            const float dy = ctx.screenUV.y - 0.5f;
            const float dist = std::sqrt(dx * dx + dy * dy);
            const float core = std::exp(-dist * dist * 14.0f);
            const float star = std::pow(std::max(0.0f, std::cos(std::atan2(dy, dx) * 6.0f + ctx.time * 0.2f)), 24.0f) *
                               std::exp(-dist * 3.0f);
            const float streak = std::exp(-std::abs(dy) * 120.0f) * std::exp(-std::abs(dx) * 2.0f);
            const float glare = (core + star * 0.8f + streak * 0.5f) * intensity;
            writeOut(n, 0, {n.param0.x * glare, n.param0.y * glare, n.param0.z * glare, 1.0f});
            break;
        }
        case ShaderNodeType::SciFiHologramMaster: {
            const Vec4 tint = readInput(n, 0);
            const float grid = saturate(readInput(n, 1).x);
            const Vec4 rim  = readInput(n, 2);
            const float alpha = saturate(readInput(n, 3).x);
            finalSurface = {
                saturate(tint.x * (0.35f + 0.85f * grid) + rim.x),
                saturate(tint.y * (0.35f + 0.85f * grid) + rim.y),
                saturate(tint.z * (0.35f + 0.85f * grid) + rim.z),
                saturate(alpha * (0.45f + 0.55f * grid))};
            break;
        }
        }
    }
    return finalSurface;
}

std::string ShaderGraph::compileToGLSL() const {
    std::vector<std::uint32_t> order;
    topologicalSort(order);

    std::ostringstream glsl;
    glsl << "#version 450\n";
    glsl << "// Unity URP-Style Compiled ShaderGraph: " << name << "\n";
    glsl << "layout(location = 0) in vec2 vUV;\n";
    glsl << "layout(location = 1) in vec3 vWorldNormal;\n";
    glsl << "layout(location = 2) in vec3 vViewDir;\n";
    glsl << "layout(location = 3) in vec3 vWorldPos;\n";
    glsl << "layout(location = 0) out vec4 outFragColor;\n";
    glsl << "layout(push_constant) uniform GraphParams { vec3 uLightDir; float uTime; } pc;\n";
    // Self-contained procedural helpers so exported GLSL matches the software evaluator exactly.
    glsl << "float sk_hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }\n";
    glsl << "float sk_noise(vec2 p) { vec2 i = floor(p); vec2 f = fract(p); vec2 u = f * f * (3.0 - 2.0 * f);\n";
    glsl << "  return mix(mix(sk_hash(i), sk_hash(i + vec2(1.0, 0.0)), u.x),\n";
    glsl << "             mix(sk_hash(i + vec2(0.0, 1.0)), sk_hash(i + vec2(1.0, 1.0)), u.x), u.y); }\n";
    glsl << "float sk_fbm(vec2 p) { float s = 0.0; float a = 0.5;\n";
    glsl << "  for (int i = 0; i < 4; ++i) { s += a * sk_noise(p); p = p * 2.02 + vec2(3.7, -1.3); a *= 0.5; } return clamp(s, 0.0, 1.0); }\n";
    glsl << "vec3 sk_rgb2hsv(vec3 c) { vec4 K = vec4(0.0, -1.0 / 3.0, 2.0 / 3.0, -1.0);\n";
    glsl << "  vec4 p = mix(vec4(c.bg, K.wz), vec4(c.gb, K.xy), step(c.b, c.g));\n";
    glsl << "  vec4 q = mix(vec4(p.xyw, c.r), vec4(c.r, p.yzx), step(p.x, c.r));\n";
    glsl << "  float d = q.x - min(q.w, q.y); float e = 1.0e-10;\n";
    glsl << "  return vec3(abs(q.z + (q.w - q.y) / (6.0 * d + e)), d / (q.x + e), q.x); }\n";
    glsl << "vec3 sk_hsv2rgb(vec3 c) { vec3 p = abs(fract(c.xxx + vec3(1.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0);\n";
    glsl << "  return c.z * mix(vec3(1.0), clamp(p - 1.0, 0.0, 1.0), c.y); }\n";
    glsl << "vec2 sk_polar(vec2 uv) { vec2 d = uv - 0.5; return vec2(length(d) * 2.0, atan(d.y, d.x) / 6.2831853 + 0.5); }\n";
    for (const auto& bp : blackboard) {
        if (!bp.exposed) continue;
        glsl << "// [Blackboard] " << bp.name << " (" << bp.referenceName << ") = vec4("
             << bp.value.x << ", " << bp.value.y << ", " << bp.value.z << ", " << bp.value.w << ")\n";
    }
    glsl << "\nvoid main() {\n";

    auto varName = [](std::uint32_t nid) { return "n_" + std::to_string(nid); };
    auto findSourceExpr = [&](const ShaderNode& dstNode, std::size_t inIdx) -> std::string {
        if (inIdx < dstNode.inputs.size()) {
            const std::uint32_t pinId = dstNode.inputs[inIdx].id;
            for (const ShaderLink& l : links_) {
                if (l.toNode == dstNode.id && l.toPin == pinId) {
                    return varName(l.fromNode);
                }
            }
            const Vec4 d = dstNode.inputs[inIdx].defaultValue;
            std::ostringstream ds;
            ds << "vec3(" << d.x << ", " << d.y << ", " << d.z << ")";
            return ds.str();
        }
        return "vec3(0.0)";
    };

    std::string finalExpr = "vec3(1.0, 0.8, 0.86)";
    std::string finalAlphaExpr = "1.0";
    for (std::uint32_t nid : order) {
        const ShaderNode* np = findNode(nid);
        if (!np) continue;
        const ShaderNode& n = *np;
        const std::string v = varName(n.id);

        switch (n.type) {
        case ShaderNodeType::UV:
            glsl << "    vec3 " << v << " = vec3(vUV, 0.0);\n";
            break;
        case ShaderNodeType::PositionWorld:
            glsl << "    vec3 " << v << " = vWorldPos;\n";
            break;
        case ShaderNodeType::NormalVector:
            glsl << "    vec3 " << v << " = normalize(vWorldNormal);\n";
            break;
        case ShaderNodeType::ViewDirection:
            glsl << "    vec3 " << v << " = normalize(vViewDir);\n";
            break;
        case ShaderNodeType::LightDirection:
            glsl << "    vec3 " << v << " = normalize(pc.uLightDir);\n";
            break;
        case ShaderNodeType::Time:
            glsl << "    vec3 " << v << " = vec3(pc.uTime, sin(pc.uTime), cos(pc.uTime));\n";
            break;
        case ShaderNodeType::BlackboardProperty:
        case ShaderNodeType::ColorConst:
        case ShaderNodeType::Vector3Const:
            glsl << "    vec3 " << v << " = vec3(" << n.param0.x << ", " << n.param0.y << ", " << n.param0.z << ");\n";
            break;
        case ShaderNodeType::FloatConst:
            glsl << "    vec3 " << v << " = vec3(" << n.param0.x << ");\n";
            break;
        case ShaderNodeType::Add:
            glsl << "    vec3 " << v << " = (" << findSourceExpr(n, 0) << ") + (" << findSourceExpr(n, 1) << ");\n";
            break;
        case ShaderNodeType::Subtract:
            glsl << "    vec3 " << v << " = (" << findSourceExpr(n, 0) << ") - (" << findSourceExpr(n, 1) << ");\n";
            break;
        case ShaderNodeType::Multiply:
            glsl << "    vec3 " << v << " = (" << findSourceExpr(n, 0) << ") * (" << findSourceExpr(n, 1) << ");\n";
            break;
        case ShaderNodeType::Lerp:
            glsl << "    vec3 " << v << " = mix(" << findSourceExpr(n, 0) << ", " << findSourceExpr(n, 1)
                 << ", clamp((" << findSourceExpr(n, 2) << ").x, 0.0, 1.0));\n";
            break;
        case ShaderNodeType::FresnelEffect:
            glsl << "    vec3 " << v << " = vec3(pow(1.0 - clamp(dot(" << findSourceExpr(n, 0) << ", "
                 << findSourceExpr(n, 1) << "), 0.0, 1.0), max(0.15, (" << findSourceExpr(n, 2) << ").x)));\n";
            break;
        case ShaderNodeType::FresnelRim:
            glsl << "    vec3 " << v << " = vec3(" << n.param0.x << ", " << n.param0.y << ", " << n.param0.z
                 << ") * smoothstep(0.42, 0.68, pow(1.0 - clamp(dot(" << findSourceExpr(n, 0) << ", "
                 << findSourceExpr(n, 1) << "), 0.0, 1.0), " << n.param0.w << "));\n";
            break;
        case ShaderNodeType::WickedCartoonSSS:
            glsl << "    vec3 " << v << " = mix(vec3(" << n.param0.x << ", " << n.param0.y << ", " << n.param0.z
                 << ") * 0.62, vec3(1.0), smoothstep(0.005, 0.055, (dot(" << findSourceExpr(n, 0) << ", "
                 << findSourceExpr(n, 1) << ") + " << n.param0.w << ") / (1.0 + " << n.param0.w << ")));\n";
            break;
        case ShaderNodeType::KajiyaHairSpecular:
            glsl << "    vec3 " << v << " = vec3(" << n.param1.x << ", " << n.param1.y << ", " << n.param1.z
                 << ") * pow(max(1.0 - abs(dot(normalize(" << findSourceExpr(n, 1) << " + " << findSourceExpr(n, 2) << "), "
                 << findSourceExpr(n, 0) << ")), 0.0), " << n.param0.z << ");\n";
            break;
        case ShaderNodeType::AnimeToonMaster:
            finalExpr = "clamp(" + findSourceExpr(n, 0) + " * " + findSourceExpr(n, 1) + " + " + findSourceExpr(n, 2) + ", 0.0, 1.0)";
            break;
        case ShaderNodeType::PBRMaster:
        case ShaderNodeType::URPLitMaster:
            finalExpr = "clamp(" + findSourceExpr(n, 0) + " + " + findSourceExpr(n, 3) + ", 0.0, 1.0)";
            break;
        case ShaderNodeType::URPUnlitMaster:
            finalExpr = "clamp(" + findSourceExpr(n, 0) + " + " + findSourceExpr(n, 1) + ", 0.0, 1.0)";
            break;
        case ShaderNodeType::SciFiHologramMaster:
            finalExpr = "clamp(" + findSourceExpr(n, 0) + " * (0.35 + 0.85 * (" + findSourceExpr(n, 1) + ").x) + " + findSourceExpr(n, 2) + ", 0.0, 1.0)";
            finalAlphaExpr = "clamp((" + findSourceExpr(n, 3) + ").x, 0.15, 1.0)";
            break;
        // --- Input / Geometry ---
        case ShaderNodeType::TangentVector:
            glsl << "    vec3 " << v << " = normalize(vec3(1.0, 0.0, 0.0));\n";
            break;
        case ShaderNodeType::BitangentVector:
            glsl << "    vec3 " << v << " = normalize(cross(normalize(vWorldNormal), normalize(vec3(1.0, 0.0, 0.0))));\n";
            break;
        case ShaderNodeType::VertexColor:
            glsl << "    vec3 " << v << " = vec3(1.0);\n";
            break;
        case ShaderNodeType::ScreenPosition:
            glsl << "    vec3 " << v << " = vec3(vUV, 0.0);\n";
            break;
        case ShaderNodeType::CameraDepth:
            glsl << "    vec3 " << v << " = vec3(1.0 - vUV.y);\n";
            break;
        case ShaderNodeType::Vector2Const:
            glsl << "    vec3 " << v << " = vec3(" << n.param0.x << ", " << n.param0.y << ", 0.0);\n";
            break;
        // --- Texture & UV ---
        case ShaderNodeType::SampleTexture2D:
            glsl << "    vec2 sk_uv_" << n.id << " = (" << findSourceExpr(n, 0) << ").xy;\n";
            glsl << "    float sk_r_" << n.id << " = length(sk_uv_" << n.id << " - vec2(0.5)) * 2.0;\n";
            glsl << "    float sk_c_" << n.id << " = clamp(1.0 - sk_r_" << n.id << ", 0.0, 1.0);\n";
            glsl << "    vec3 " << v << " = vec3(sk_c_" << n.id << ", sk_c_" << n.id << " * sk_c_" << n.id
                 << " * 0.68, sk_c_" << n.id << " * sk_c_" << n.id << " * sk_c_" << n.id << " * 0.35);\n";
            break;
        case ShaderNodeType::TilingAndOffset:
            glsl << "    vec2 sk_tl_" << n.id << " = (" << findSourceExpr(n, 1) << ").xy;\n";
            glsl << "    vec2 sk_of_" << n.id << " = (" << findSourceExpr(n, 2) << ").xy;\n";
            glsl << "    vec3 " << v << " = vec3((" << findSourceExpr(n, 0) << ").xy * sk_tl_" << n.id
                 << " + sk_of_" << n.id << ", 0.0);\n";
            break;
        case ShaderNodeType::RotateUV:
            glsl << "    vec2 sk_uv" << n.id << " = (" << findSourceExpr(n, 0) << ").xy;\n";
            glsl << "    vec2 sk_ctr" << n.id << " = (" << findSourceExpr(n, 1) << ").xy;\n";
            glsl << "    float sk_ang" << n.id << " = (" << findSourceExpr(n, 2) << ").x;\n";
            glsl << "    vec2 sk_d" << n.id << " = sk_uv" << n.id << " - sk_ctr" << n.id << ";\n";
            glsl << "    float sk_cs" << n.id << " = cos(sk_ang" << n.id << ");\n";
            glsl << "    float sk_sn" << n.id << " = sin(sk_ang" << n.id << ");\n";
            glsl << "    vec3 " << v << " = vec3(sk_ctr" << n.id << " + vec2(sk_d" << n.id << ".x * sk_cs" << n.id
                 << " - sk_d" << n.id << ".y * sk_sn" << n.id << ", sk_d" << n.id << ".x * sk_sn" << n.id
                 << " + sk_d" << n.id << ".y * sk_cs" << n.id << "), 0.0);\n";
            break;
        case ShaderNodeType::PolarCoordinates:
            glsl << "    vec2 sk_p" << n.id << " = sk_polar((" << findSourceExpr(n, 0) << ").xy);\n";
            glsl << "    vec3 " << v << " = vec3(sk_p" << n.id << ".x * (" << findSourceExpr(n, 1)
                 << ").x, sk_p" << n.id << ".y * (" << findSourceExpr(n, 2) << ").x, 0.0);\n";
            break;
        case ShaderNodeType::TwirlUV:
            glsl << "    vec2 sk_d" << n.id << " = (" << findSourceExpr(n, 0) << ").xy - vec2(0.5);\n";
            glsl << "    float sk_a" << n.id << " = (" << findSourceExpr(n, 1) << ").x * length(sk_d" << n.id << ");\n";
            glsl << "    float sk_c" << n.id << " = cos(sk_a" << n.id << "); float sk_s" << n.id << " = sin(sk_a" << n.id << ");\n";
            glsl << "    vec3 " << v << " = vec3(0.5 + vec2(sk_d" << n.id << ".x * sk_c" << n.id << " - sk_d" << n.id
                 << ".y * sk_s" << n.id << ", sk_d" << n.id << ".x * sk_s" << n.id << " + sk_d" << n.id
                 << ".y * sk_c" << n.id << "), 0.0);\n";
            break;
        case ShaderNodeType::RadialShearUV:
            glsl << "    vec2 sk_suv" << n.id << " = (" << findSourceExpr(n, 0) << ").xy;\n";
            glsl << "    vec2 sk_str" << n.id << " = (" << findSourceExpr(n, 1) << ").xy;\n";
            glsl << "    vec2 sk_rd" << n.id << " = sk_suv" << n.id << " - vec2(0.5);\n";
            glsl << "    float sk_r2" << n.id << " = dot(sk_rd" << n.id << ", sk_rd" << n.id << ");\n";
            glsl << "    vec3 " << v << " = vec3(sk_suv" << n.id << ".x - sk_rd" << n.id << ".y * sk_str" << n.id
                 << ".x * sk_r2" << n.id << ", sk_suv" << n.id << ".y + sk_rd" << n.id << ".x * sk_str" << n.id
                 << ".y * sk_r2" << n.id << ", 0.0);\n";
            break;
        case ShaderNodeType::FlipbookUV:
            glsl << "    float sk_cols" << n.id << " = max(1.0, " << n.param0.x << ");\n";
            glsl << "    float sk_rows" << n.id << " = max(1.0, " << n.param0.y << ");\n";
            glsl << "    float sk_fps" << n.id << " = " << n.param0.z << ";\n";
            glsl << "    float sk_tile" << n.id << " = floor((" << findSourceExpr(n, 1) << ").x + pc.uTime * sk_fps" << n.id << ");\n";
            glsl << "    float sk_idx" << n.id << " = mod(max(0.0, sk_tile" << n.id << "), sk_cols" << n.id << " * sk_rows" << n.id << ");\n";
            glsl << "    float sk_col" << n.id << " = mod(sk_idx" << n.id << ", sk_cols" << n.id << ");\n";
            glsl << "    float sk_row" << n.id << " = floor(sk_idx" << n.id << " / sk_cols" << n.id << ");\n";
            glsl << "    vec2 sk_fuv" << n.id << " = clamp((" << findSourceExpr(n, 0) << ").xy, 0.0, 1.0);\n";
            glsl << "    vec3 " << v << " = vec3((sk_fuv" << n.id << ".x + sk_col" << n.id << ") / sk_cols" << n.id
                 << ", (sk_fuv" << n.id << ".y + sk_row" << n.id << ") / sk_rows" << n.id << ", 0.0);\n";
            break;
        // --- Artistic ---
        case ShaderNodeType::BlendColor:
            glsl << "    vec3 sk_a" << n.id << " = " << findSourceExpr(n, 0) << ";\n";
            glsl << "    vec3 sk_b" << n.id << " = " << findSourceExpr(n, 1) << ";\n";
            glsl << "    float sk_op" << n.id << " = clamp((" << findSourceExpr(n, 2) << ").x, 0.0, 1.0);\n";
            glsl << "    vec3 " << v << " = mix(sk_a" << n.id << ", 1.0 - (1.0 - clamp(sk_a" << n.id
                 << ", 0.0, 1.0)) * (1.0 - clamp(sk_b" << n.id << ", 0.0, 1.0)), sk_op" << n.id << ");\n";
            break;
        case ShaderNodeType::Contrast:
            glsl << "    float sk_k" << n.id << " = (" << findSourceExpr(n, 1) << ").x;\n";
            glsl << "    vec3 " << v << " = (" << findSourceExpr(n, 0) << " - vec3(0.5)) * sk_k" << n.id << " + vec3(0.5);\n";
            break;
        case ShaderNodeType::HueShift:
            glsl << "    vec3 sk_hsv" << n.id << " = sk_rgb2hsv(clamp(" << findSourceExpr(n, 0) << ", 0.0, 1.0));\n";
            glsl << "    sk_hsv" << n.id << ".x += (" << findSourceExpr(n, 1) << ").x;\n";
            glsl << "    vec3 " << v << " = sk_hsv2rgb(sk_hsv" << n.id << ");\n";
            break;
        case ShaderNodeType::Saturation:
            glsl << "    vec3 sk_c" << n.id << " = " << findSourceExpr(n, 0) << ";\n";
            glsl << "    float sk_l" << n.id << " = dot(sk_c" << n.id << ", vec3(0.2126, 0.7152, 0.0722));\n";
            glsl << "    vec3 " << v << " = mix(vec3(sk_l" << n.id << "), sk_c" << n.id << ", ("
                 << findSourceExpr(n, 1) << ").x);\n";
            break;
        case ShaderNodeType::ReplaceColor:
            glsl << "    vec3 sk_c" << n.id << " = " << findSourceExpr(n, 0) << ";\n";
            glsl << "    float sk_m" << n.id << " = 1.0 - clamp(length(sk_c" << n.id << " - vec3("
                 << n.param0.x << ", " << n.param0.y << ", " << n.param0.z << ")) / max(0.02, "
                 << n.param0.w << "), 0.0, 1.0);\n";
            glsl << "    vec3 " << v << " = mix(sk_c" << n.id << ", " << findSourceExpr(n, 1) << ", sk_m" << n.id << ");\n";
            break;
        case ShaderNodeType::InvertColors:
            glsl << "    vec3 " << v << " = vec3(1.0) - clamp(" << findSourceExpr(n, 0) << ", 0.0, 1.0);\n";
            break;
        case ShaderNodeType::ColorRamp: {
            std::ostringstream c0, c1, c2;
            c0 << "vec3(" << n.param0.x << ", " << n.param0.y << ", " << n.param0.z << ")";
            c2 << "vec3(" << n.param1.x << ", " << n.param1.y << ", " << n.param1.z << ")";
            c1 << "mix(" << c0.str() << ", " << c2.str() << ", 0.55) * 1.18";
            glsl << "    float sk_t" << n.id << " = clamp((" << findSourceExpr(n, 0) << ").x, 0.0, 1.0);\n";
            glsl << "    vec3 " << v << " = (sk_t" << n.id << " < 0.5) ? mix(" << c0.str() << ", " << c1.str()
                 << ", sk_t" << n.id << " * 2.0) : mix(" << c1.str() << ", " << c2.str() << ", (sk_t" << n.id
                 << " - 0.5) * 2.0);\n";
            break;
        }
        // --- Math ---
        case ShaderNodeType::Divide:
            glsl << "    vec3 sk_b" << n.id << " = " << findSourceExpr(n, 1) << ";\n";
            glsl << "    sk_b" << n.id << " = sign(sk_b" << n.id << ") * max(abs(sk_b" << n.id << "), vec3(1.0e-5));\n";
            glsl << "    vec3 " << v << " = " << findSourceExpr(n, 0) << " / sk_b" << n.id << ";\n";
            break;
        case ShaderNodeType::Power:
            glsl << "    vec3 " << v << " = pow(max(" << findSourceExpr(n, 0) << ", vec3(0.0)), vec3(max(0.05, ("
                 << findSourceExpr(n, 1) << ").x)));\n";
            break;
        case ShaderNodeType::SquareRoot:
            glsl << "    vec3 " << v << " = sqrt(vec3(max(0.0, (" << findSourceExpr(n, 0) << ").x)));\n";
            break;
        case ShaderNodeType::OneMinus:
            glsl << "    vec3 " << v << " = vec3(1.0) - " << findSourceExpr(n, 0) << ";\n";
            break;
        case ShaderNodeType::SaturateNode:
            glsl << "    vec3 " << v << " = clamp(" << findSourceExpr(n, 0) << ", 0.0, 1.0);\n";
            break;
        case ShaderNodeType::ClampNode:
            glsl << "    float sk_lo" << n.id << " = (" << findSourceExpr(n, 1) << ").x;\n";
            glsl << "    float sk_hi" << n.id << " = max(sk_lo" << n.id << ", (" << findSourceExpr(n, 2) << ").x);\n";
            glsl << "    vec3 " << v << " = clamp(" << findSourceExpr(n, 0) << ", sk_lo" << n.id << ", sk_hi" << n.id << ");\n";
            break;
        case ShaderNodeType::SmoothstepNode:
            glsl << "    float sk_e1" << n.id << " = (" << findSourceExpr(n, 0) << ").x;\n";
            glsl << "    float sk_e2" << n.id << " = (" << findSourceExpr(n, 1) << ").x;\n";
            glsl << "    vec3 " << v << " = vec3(smoothstep(sk_e1" << n.id << ", sk_e2" << n.id << ", ("
                 << findSourceExpr(n, 2) << ").x));\n";
            break;
        case ShaderNodeType::StepNode:
            glsl << "    float sk_edge" << n.id << " = (" << findSourceExpr(n, 0) << ").x;\n";
            glsl << "    vec3 " << v << " = vec3(step(sk_edge" << n.id << ", (" << findSourceExpr(n, 1) << ").x));\n";
            break;
        case ShaderNodeType::FractionNode:
            glsl << "    vec3 " << v << " = fract(" << findSourceExpr(n, 0) << ");\n";
            break;
        case ShaderNodeType::Posterize:
            glsl << "    float sk_st" << n.id << " = max(2.0, (" << findSourceExpr(n, 1) << ").x);\n";
            glsl << "    vec3 " << v << " = floor(" << findSourceExpr(n, 0) << " * sk_st" << n.id << ") / sk_st" << n.id << ";\n";
            break;
        case ShaderNodeType::RemapNode:
            glsl << "    float sk_v" << n.id << " = (" << findSourceExpr(n, 0) << ").x;\n";
            glsl << "    float sk_rt" << n.id << " = (sk_v" << n.id << " - " << n.param0.x << ") / max(1.0e-5, "
                 << (n.param0.y - n.param0.x) << ");\n";
            glsl << "    vec3 " << v << " = vec3(mix(" << n.param0.z << ", " << n.param0.w << ", sk_rt" << n.id << "));\n";
            break;
        case ShaderNodeType::SineWave:
            glsl << "    vec3 " << v << " = vec3(sin((" << findSourceExpr(n, 0) << ").x));\n";
            break;
        case ShaderNodeType::CosineWave:
            glsl << "    vec3 " << v << " = vec3(cos((" << findSourceExpr(n, 0) << ").x));\n";
            break;
        case ShaderNodeType::CrossProduct:
            glsl << "    vec3 " << v << " = cross(" << findSourceExpr(n, 0) << ", " << findSourceExpr(n, 1) << ");\n";
            break;
        case ShaderNodeType::NormalizeVec:
            glsl << "    vec3 " << v << " = normalize(" << findSourceExpr(n, 0) << " + vec3(1.0e-6));\n";
            break;
        case ShaderNodeType::Dot:
            glsl << "    vec3 " << v << " = vec3(dot(" << findSourceExpr(n, 0) << ", " << findSourceExpr(n, 1) << "));\n";
            break;
        // --- Procedural shapes & noise ---
        case ShaderNodeType::VoronoiNoise:
            glsl << "    vec2 sk_vuv" << n.id << " = (" << findSourceExpr(n, 0) << ").xy * max(1.0, ("
                 << findSourceExpr(n, 1) << ").x);\n";
            glsl << "    vec2 sk_vcell" << n.id << " = floor(sk_vuv" << n.id << ");\n";
            glsl << "    float sk_vf1" << n.id << " = 8.0; float sk_vf2" << n.id << " = 8.0;\n";
            glsl << "    for (int oy = -1; oy <= 1; ++oy) { for (int ox = -1; ox <= 1; ++ox) {\n";
            glsl << "      vec2 sk_off" << n.id << " = vec2(float(ox), float(oy)) +\n";
            glsl << "        vec2(sk_hash(sk_vcell" << n.id << " + vec2(float(ox), float(oy))),\n";
            glsl << "             sk_hash(sk_vcell" << n.id << " + vec2(float(oy) + 19.0, float(ox) + 7.0))) - fract(sk_vuv" << n.id << ");\n";
            glsl << "      float sk_d" << n.id << " = length(sk_off" << n.id << ");\n";
            glsl << "      if (sk_d" << n.id << " < sk_vf1" << n.id << ") { sk_vf2" << n.id << " = sk_vf1" << n.id
                 << "; sk_vf1" << n.id << " = sk_d" << n.id << "; } else if (sk_d" << n.id << " < sk_vf2" << n.id
                 << ") { sk_vf2" << n.id << " = sk_d" << n.id << "; }\n";
            glsl << "    } }\n";
            glsl << "    vec3 " << v << " = vec3(clamp(sk_vf1" << n.id << ", 0.0, 1.0));\n";
            break;
        case ShaderNodeType::SimpleNoise:
            glsl << "    vec3 " << v << " = vec3(sk_noise((" << findSourceExpr(n, 0) << ").xy * max(1.0, ("
                 << findSourceExpr(n, 1) << ").x)));\n";
            break;
        case ShaderNodeType::GradientNoise:
            glsl << "    vec3 " << v << " = vec3(sk_fbm((" << findSourceExpr(n, 0) << ").xy * max(1.0, ("
                 << findSourceExpr(n, 1) << ").x)));\n";
            break;
        case ShaderNodeType::Checkerboard:
            glsl << "    vec2 sk_cuv" << n.id << " = (" << findSourceExpr(n, 0) << ").xy * vec2(max(1.0, "
                 << n.param0.x << "), max(1.0, " << n.param0.y << "));\n";
            glsl << "    float sk_chk" << n.id << " = mod(floor(sk_cuv" << n.id << ".x) + floor(sk_cuv" << n.id << ".y), 2.0);\n";
            glsl << "    vec3 " << v << " = mix(" << findSourceExpr(n, 1) << ", " << findSourceExpr(n, 2)
                 << ", sk_chk" << n.id << ");\n";
            break;
        case ShaderNodeType::RoundedRectangle:
            glsl << "    vec2 sk_ruv" << n.id << " = (" << findSourceExpr(n, 0) << ").xy;\n";
            glsl << "    float sk_hw" << n.id << " = (" << findSourceExpr(n, 1) << ").x * 0.5;\n";
            glsl << "    float sk_hh" << n.id << " = (" << findSourceExpr(n, 2) << ").x * 0.5;\n";
            glsl << "    float sk_rr" << n.id << " = min(min(sk_hw" << n.id << ", sk_hh" << n.id << "), ("
                 << findSourceExpr(n, 3) << ").x);\n";
            glsl << "    vec2 sk_q" << n.id << " = abs(sk_ruv" << n.id << " - vec2(0.5)) - vec2(sk_hw" << n.id
                 << " - sk_rr" << n.id << ", sk_hh" << n.id << " - sk_rr" << n.id << ");\n";
            glsl << "    float sk_dst" << n.id << " = length(max(sk_q" << n.id << ", 0.0)) + min(max(sk_q" << n.id
                 << ".x, sk_q" << n.id << ".y), 0.0) - sk_rr" << n.id << ";\n";
            glsl << "    vec3 " << v << " = vec3(1.0 - smoothstep(-0.004, 0.004, sk_dst" << n.id << "));\n";
            break;
        case ShaderNodeType::EllipseShape:
            glsl << "    vec2 sk_euv" << n.id << " = (" << findSourceExpr(n, 0) << ").xy;\n";
            glsl << "    float sk_ew" << n.id << " = max(0.02, (" << findSourceExpr(n, 1) << ").x * 0.5);\n";
            glsl << "    float sk_eh" << n.id << " = max(0.02, (" << findSourceExpr(n, 2) << ").x * 0.5);\n";
            glsl << "    float sk_ed" << n.id << " = length((sk_euv" << n.id << " - vec2(0.5)) / vec2(sk_ew" << n.id
                 << ", sk_eh" << n.id << "));\n";
            glsl << "    vec3 " << v << " = vec3(1.0 - smoothstep(0.96, 1.02, sk_ed" << n.id << "));\n";
            break;
        case ShaderNodeType::PolygonHexShape:
            glsl << "    vec2 sk_puv" << n.id << " = (" << findSourceExpr(n, 0) << ").xy - vec2(0.5);\n";
            glsl << "    float sk_sides" << n.id << " = max(3.0, (" << findSourceExpr(n, 1) << ").x);\n";
            glsl << "    float sk_prad" << n.id << " = max(0.05, (" << findSourceExpr(n, 2) << ").x * 0.5);\n";
            glsl << "    float sk_ang" << n.id << " = atan(sk_puv" << n.id << ".x, sk_puv" << n.id << ".y) + 3.14159265;\n";
            glsl << "    float sk_slice" << n.id << " = 6.2831853 / sk_sides" << n.id << ";\n";
            glsl << "    float sk_dd" << n.id << " = cos(floor(0.5 + sk_ang" << n.id << " / sk_slice" << n.id << ") * sk_slice"
                 << n.id << " - sk_ang" << n.id << ") * length(sk_puv" << n.id << ");\n";
            glsl << "    vec3 " << v << " = vec3(1.0 - smoothstep(sk_prad" << n.id << " - 0.004, sk_prad" << n.id
                 << " + 0.004, sk_dd" << n.id << "));\n";
            break;
        // --- Utility / channel / logic ---
        case ShaderNodeType::SplitChannels:
            glsl << "    vec3 sk_sc" << n.id << " = " << findSourceExpr(n, 0) << ";\n";
            glsl << "    vec3 " << v << " = sk_sc" << n.id << ";\n";
            break;
        case ShaderNodeType::CombineChannels:
            glsl << "    vec3 " << v << " = vec3((" << findSourceExpr(n, 0) << ").x, (" << findSourceExpr(n, 1)
                 << ").x, (" << findSourceExpr(n, 2) << ").x);\n";
            break;
        case ShaderNodeType::BranchIf:
            glsl << "    vec3 " << v << " = ((" << findSourceExpr(n, 0) << ").x > 0.5) ? (" << findSourceExpr(n, 1)
                 << ") : (" << findSourceExpr(n, 2) << ");\n";
            break;
        // --- Anime / stylized ---
        case ShaderNodeType::ToonRampStep:
            glsl << "    vec3 " << v << " = vec3(smoothstep(" << n.param0.x << ", " << n.param0.y << ", ("
                 << findSourceExpr(n, 0) << ").x));\n";
            break;
        case ShaderNodeType::SdfFaceShadow:
            glsl << "    vec2 sk_fuv" << n.id << " = (" << findSourceExpr(n, 0) << ").xy;\n";
            glsl << "    vec3 sk_lv" << n.id << " = " << findSourceExpr(n, 1) << ";\n";
            glsl << "    float sk_mu" << n.id << " = (sk_lv" << n.id << ".x >= 0.0) ? (sk_fuv" << n.id
                 << ".x * 2.0 - 1.0) : -(sk_fuv" << n.id << ".x * 2.0 - 1.0);\n";
            glsl << "    float sk_sdf" << n.id << " = clamp(0.52 + 0.36 * sk_mu" << n.id << " + 0.14 * cos((sk_fuv" << n.id
                 << ".y * 2.0 - 1.0) * 2.4), 0.0, 1.0);\n";
            glsl << "    vec3 " << v << " = vec3(smoothstep(0.5, 0.62, sk_sdf" << n.id << "));\n";
            break;
        case ShaderNodeType::HalftoneScreentone:
            glsl << "    vec2 sk_huv" << n.id << " = (" << findSourceExpr(n, 0) << ").xy;\n";
            glsl << "    float sk_shade" << n.id << " = clamp((" << findSourceExpr(n, 1) << ").x, 0.0, 1.0);\n";
            glsl << "    float sk_frq" << n.id << " = max(4.0, " << n.param0.x << ");\n";
            glsl << "    float sk_gx" << n.id << " = sin(sk_huv" << n.id << ".x * sk_frq" << n.id << " * 3.14159) * sin(sk_huv"
                 << n.id << ".y * sk_frq" << n.id << " * 3.14159);\n";
            glsl << "    vec3 " << v << " = vec3(((sk_shade" << n.id << " + sk_gx" << n.id << " * 0.35) > "
                 << n.param0.y << ") ? 1.0 : 0.45);\n";
            break;
        case ShaderNodeType::SunFlareGlare: {
            glsl << "    vec2 sk_fl" << n.id << " = vUV - vec2(0.5);\n";
            glsl << "    float sk_fd" << n.id << " = length(sk_fl" << n.id << ");\n";
            glsl << "    float sk_fcore" << n.id << " = exp(-sk_fd" << n.id << " * sk_fd" << n.id << " * 14.0);\n";
            glsl << "    float sk_fstar" << n.id << " = pow(max(0.0, cos(atan(sk_fl" << n.id << ".y, sk_fl" << n.id
                 << ".x) * 6.0 + pc.uTime * 0.2)), 24.0) * exp(-sk_fd" << n.id << " * 3.0);\n";
            glsl << "    float sk_fstreak" << n.id << " = exp(-abs(sk_fl" << n.id << ".y) * 120.0) * exp(-abs(sk_fl"
                 << n.id << ".x) * 2.0);\n";
            glsl << "    float sk_fglare" << n.id << " = (sk_fcore" << n.id << " + sk_fstar" << n.id << " * 0.8 + sk_fstreak"
                 << n.id << " * 0.5) * max(0.0, (" << findSourceExpr(n, 0) << ").x);\n";
            glsl << "    vec3 " << v << " = vec3(" << n.param0.x << ", " << n.param0.y << ", " << n.param0.z
                 << ") * sk_fglare" << n.id << ";\n";
            break;
        }
        default:
            glsl << "    vec3 " << v << " = vec3(" << n.param0.x << ", " << n.param0.y << ", " << n.param0.z << "); // URP op #" << static_cast<int>(n.type) << "\n";
            break;
        }
    }

    glsl << "    outFragColor = vec4(" << finalExpr << ", " << finalAlphaExpr << ");\n";
    glsl << "}\n";
    return glsl.str();
}

std::vector<std::uint8_t> ShaderGraph::renderPreviewSphereRGBA(
    std::uint32_t size,
    float timeSec,
    const std::unordered_map<std::string, Vec4>* overrides,
    const ImageData* optionalTex) const {
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4u, 0u);
    const Vec3 lightDir = normalize(Vec3{-0.45f, 0.68f, 0.58f});

    for (std::uint32_t py = 0; py < size; ++py) {
        const float ny = 1.0f - (static_cast<float>(py) + 0.5f) / static_cast<float>(size) * 2.0f;
        for (std::uint32_t px = 0; px < size; ++px) {
            const float nx = (static_cast<float>(px) + 0.5f) / static_cast<float>(size) * 2.0f - 1.0f;
            const float r2 = nx * nx + ny * ny;
            const std::size_t idx = (static_cast<std::size_t>(py) * size + px) * 4u;

            const bool odd = (((px / 10u) + (py / 10u)) & 1u) != 0u;
            const float bgR = odd ? 0.13f : 0.09f;
            const float bgG = odd ? 0.14f : 0.10f;
            const float bgB = odd ? 0.19f : 0.14f;

            if (r2 > 0.88f) {
                const bool isOutline = (r2 <= 0.93f);
                if (isOutline) {
                    rgba[idx + 0] = isSciFiCategory ? 38u : 42u;
                    rgba[idx + 1] = isSciFiCategory ? 195u : 28u;
                    rgba[idx + 2] = isSciFiCategory ? 235u : 58u;
                    rgba[idx + 3] = 255u;
                } else {
                    rgba[idx + 0] = static_cast<std::uint8_t>(bgR * 255.0f);
                    rgba[idx + 1] = static_cast<std::uint8_t>(bgG * 255.0f);
                    rgba[idx + 2] = static_cast<std::uint8_t>(bgB * 255.0f);
                    rgba[idx + 3] = 255u;
                }
                continue;
            }

            const float sx = nx / std::sqrt(0.88f);
            const float sy = ny / std::sqrt(0.88f);
            const float sz = std::sqrt(std::max(0.0f, 1.0f - sx * sx - sy * sy));

            ShaderEvalContext ctx;
            ctx.worldPos = {sx, sy, sz};
            ctx.normal = normalize(Vec3{sx, sy, sz});
            ctx.tangent = normalize(Vec3{-sz, 0.0f, sx});
            ctx.viewDir = {0.0f, 0.0f, 1.0f};
            ctx.lightDir = lightDir;
            ctx.uv = {sx * 0.5f + 0.5f, 0.5f - sy * 0.5f};
            ctx.screenUV = {static_cast<float>(px) / static_cast<float>(size), static_cast<float>(py) / static_cast<float>(size)};
            ctx.time = timeSec;
            ctx.materialOverrides = overrides;
            ctx.boundSpriteAtlas = optionalTex;

            const Vec4 col = evaluateSurface(ctx);
            const float a = saturate(col.w);
            const float linR = lerp(bgR, saturate(col.x), a);
            const float linG = lerp(bgG, saturate(col.y), a);
            const float linB = lerp(bgB, saturate(col.z), a);
            rgba[idx + 0] = static_cast<std::uint8_t>(clamp(std::pow(linR, 1.0f / 2.2f) * 255.0f, 0.0f, 255.0f));
            rgba[idx + 1] = static_cast<std::uint8_t>(clamp(std::pow(linG, 1.0f / 2.2f) * 255.0f, 0.0f, 255.0f));
            rgba[idx + 2] = static_cast<std::uint8_t>(clamp(std::pow(linB, 1.0f / 2.2f) * 255.0f, 0.0f, 255.0f));
            rgba[idx + 3] = 255u;
        }
    }
    return rgba;
}

ShaderGraph ShaderGraph::makeAnimeSkinSdfPreset() {
    ShaderGraph g;
    g.name = "SakuraToonSkin_SDF";
    g.addBlackboardProperty({"Skin Base Color", "_BaseColor", ShaderPinType::Vec4, {1.0f, 0.80f, 0.72f, 1.0f}, 0.0f, 1.0f, {}, true});
    g.addBlackboardProperty({"Rim Glow Tint", "_RimColor", ShaderPinType::Vec4, {0.96f, 0.62f, 0.84f, 1.0f}, 0.0f, 1.0f, {}, true});

    const auto nN = g.addNode(ShaderNodeType::NormalVector, 26.0f, 34.0f);
    const auto nL = g.addNode(ShaderNodeType::LightDirection, 26.0f, 152.0f);
    const auto nV = g.addNode(ShaderNodeType::ViewDirection, 26.0f, 270.0f);
    const auto nCol = g.addNode(ShaderNodeType::BlackboardProperty, 286.0f, 20.0f, "Prop: Skin Base Color");
    g.nodesMut().back().stringParam = "_BaseColor";
    g.nodesMut().back().param0 = {1.0f, 0.80f, 0.72f, 1.0f};
    const auto nSSS = g.addNode(ShaderNodeType::WickedCartoonSSS, 286.0f, 148.0f);
    const auto nRim = g.addNode(ShaderNodeType::FresnelRim, 286.0f, 300.0f);
    const auto nMaster = g.addNode(ShaderNodeType::AnimeToonMaster, 600.0f, 118.0f);

    g.connect(nN, 0, nSSS, 0);
    g.connect(nL, 0, nSSS, 1);
    g.connect(nN, 0, nRim, 0);
    g.connect(nV, 0, nRim, 1);
    g.connect(nCol, 0, nMaster, 0);
    g.connect(nSSS, 0, nMaster, 1);
    g.connect(nRim, 0, nMaster, 2);
    return g;
}

ShaderGraph ShaderGraph::makeCelestialHairAngelRingPreset() {
    ShaderGraph g;
    g.name = "CelestialHair_KajiyaAngelRing";
    g.addBlackboardProperty({"Hair Albedo", "_HairColor", ShaderPinType::Vec4, {0.14f, 0.18f, 0.44f, 1.0f}, 0.0f, 1.0f, {}, true});
    g.addBlackboardProperty({"Angel Ring Sheen", "_SheenTint", ShaderPinType::Vec4, {0.52f, 0.78f, 1.0f, 1.0f}, 0.0f, 1.0f, {}, true});

    const auto nN = g.addNode(ShaderNodeType::NormalVector, 26.0f, 30.0f);
    const auto nV = g.addNode(ShaderNodeType::ViewDirection, 26.0f, 150.0f);
    const auto nL = g.addNode(ShaderNodeType::LightDirection, 26.0f, 270.0f);
    const auto nCol = g.addNode(ShaderNodeType::BlackboardProperty, 284.0f, 18.0f, "Prop: Hair Albedo");
    g.nodesMut().back().stringParam = "_HairColor";
    g.nodesMut().back().param0 = {0.14f, 0.18f, 0.44f, 1.0f};
    const auto nSSS = g.addNode(ShaderNodeType::WickedCartoonSSS, 284.0f, 146.0f);
    const auto nHair = g.addNode(ShaderNodeType::KajiyaHairSpecular, 284.0f, 294.0f);
    const auto nMaster = g.addNode(ShaderNodeType::AnimeToonMaster, 598.0f, 114.0f);

    g.connect(nN, 0, nSSS, 0);
    g.connect(nL, 0, nSSS, 1);
    g.connect(nN, 0, nHair, 0);
    g.connect(nV, 0, nHair, 1);
    g.connect(nL, 0, nHair, 2);
    g.connect(nCol, 0, nMaster, 0);
    g.connect(nSSS, 0, nMaster, 1);
    g.connect(nHair, 0, nMaster, 2);
    return g;
}

ShaderGraph ShaderGraph::makeSpiritBladeAuraPreset() {
    ShaderGraph g;
    g.name = "SpiritKatana_VoronoiAura";
    g.addBlackboardProperty({"Blade Core Tint", "_BladeColor", ShaderPinType::Vec4, {1.0f, 0.45f, 0.78f, 1.0f}, 0.0f, 1.0f, {}, true});

    const auto nUv = g.addNode(ShaderNodeType::UV, 26.0f, 36.0f);
    const auto nN = g.addNode(ShaderNodeType::NormalVector, 26.0f, 156.0f);
    const auto nV = g.addNode(ShaderNodeType::ViewDirection, 26.0f, 276.0f);
    const auto nVor = g.addNode(ShaderNodeType::VoronoiNoise, 284.0f, 22.0f);
    const auto nCol = g.addNode(ShaderNodeType::BlackboardProperty, 284.0f, 150.0f, "Prop: Blade Core Tint");
    g.nodesMut().back().stringParam = "_BladeColor";
    g.nodesMut().back().param0 = {1.0f, 0.45f, 0.78f, 1.0f};
    const auto nRim = g.addNode(ShaderNodeType::FresnelRim, 284.0f, 286.0f);
    const auto nMaster = g.addNode(ShaderNodeType::AnimeToonMaster, 598.0f, 118.0f);

    g.connect(nUv, 0, nVor, 0);
    g.connect(nN, 0, nRim, 0);
    g.connect(nV, 0, nRim, 1);
    g.connect(nCol, 0, nMaster, 0);
    g.connect(nVor, 0, nMaster, 1);
    g.connect(nRim, 0, nMaster, 2);
    return g;
}

ShaderGraph ShaderGraph::makeNatureFireEmberFlipbookPreset() {
    ShaderGraph g;
    g.name = "Nature_FireEmberFlipbook";
    g.isSciFiCategory = false;
    g.addBlackboardProperty({"Ember Core Color", "_FireHotColor", ShaderPinType::Vec4, {1.0f, 0.78f, 0.22f, 1.0f}, 0.0f, 2.0f, {}, true});

    const auto nUv   = g.addNode(ShaderNodeType::UV, 24.0f, 26.0f);
    const auto nFlip = g.addNode(ShaderNodeType::FlipbookUV, 230.0f, 26.0f, "Flipbook 4x4 (16 FPS)");
    const auto nTex  = g.addNode(ShaderNodeType::SampleTexture2D, 450.0f, 26.0f, "Sample Fire Sprite Atlas");
    const auto nNoise= g.addNode(ShaderNodeType::GradientNoise, 230.0f, 190.0f, "Turbulence FBM");
    const auto nRamp = g.addNode(ShaderNodeType::ColorRamp, 450.0f, 190.0f, "Blackbody Flame Ramp");
    g.nodesMut().back().param0 = {0.55f, 0.08f, 0.02f, 1.0f};
    g.nodesMut().back().param1 = {1.00f, 0.84f, 0.26f, 1.0f};
    const auto nMul  = g.addNode(ShaderNodeType::Multiply, 660.0f, 92.0f);
    const auto nUnlit= g.addNode(ShaderNodeType::URPUnlitMaster, 860.0f, 82.0f);

    g.connect(nUv, 0, nFlip, 0);
    g.connect(nFlip, 0, nTex, 0);
    g.connect(nUv, 0, nNoise, 0);
    g.connect(nNoise, 0, nRamp, 0);
    g.connect(nTex, 0, nMul, 0);
    g.connect(nRamp, 0, nMul, 1);
    g.connect(nMul, 0, nUnlit, 0);
    g.connect(nRamp, 0, nUnlit, 1);
    g.connect(nTex, 1, nUnlit, 2);
    return g;
}

ShaderGraph ShaderGraph::makeStylizedWaterCausticsPreset() {
    ShaderGraph g;
    g.name = "Stylized_WaterCausticsFoam";
    g.isSciFiCategory = false;
    g.addBlackboardProperty({"Shallow Lagoon Color", "_WaterTint", ShaderPinType::Vec4, {0.10f, 0.62f, 0.84f, 1.0f}, 0.0f, 1.0f, {}, true});

    const auto nUv  = g.addNode(ShaderNodeType::UV, 24.0f, 30.0f);
    const auto nVor = g.addNode(ShaderNodeType::VoronoiNoise, 240.0f, 30.0f, "Caustic Cells");
    g.nodesMut().back().param0 = {7.5f, 1.0f, 0.0f, 0.0f};
    const auto nCol = g.addNode(ShaderNodeType::BlackboardProperty, 240.0f, 175.0f, "Prop: Shallow Lagoon");
    g.nodesMut().back().stringParam = "_WaterTint";
    g.nodesMut().back().param0 = {0.10f, 0.62f, 0.84f, 1.0f};
    const auto nFoam= g.addNode(ShaderNodeType::ColorConst, 240.0f, 295.0f, "Crest Foam White");
    g.nodesMut().back().param0 = {0.86f, 0.98f, 1.0f, 1.0f};
    const auto nMix = g.addNode(ShaderNodeType::Lerp, 495.0f, 140.0f);
    const auto nLit = g.addNode(ShaderNodeType::URPLitMaster, 735.0f, 100.0f);

    g.connect(nUv, 0, nVor, 0);
    g.connect(nCol, 0, nMix, 0);
    g.connect(nFoam, 0, nMix, 1);
    g.connect(nVor, 1, nMix, 2); // Voronoi crisp edge drives foam!
    g.connect(nMix, 0, nLit, 0);
    return g;
}

ShaderGraph ShaderGraph::makeSciFiCyberHologramPreset() {
    ShaderGraph g;
    g.name = "SciFi_CyberHologramScanline";
    g.isSciFiCategory = true;
    g.addBlackboardProperty({"Hologram Cyan", "_HoloTint", ShaderPinType::Vec4, {0.08f, 0.92f, 1.0f, 1.0f}, 0.0f, 2.0f, {}, true});
    g.addBlackboardProperty({"Edge Glitch Magenta", "_HoloRim", ShaderPinType::Vec4, {1.0f, 0.22f, 0.86f, 1.0f}, 0.0f, 2.0f, {}, true});

    // Compact 3-column layout so the whole graph (incl. the URP Master Stack) fits the Studio canvas
    const auto nPos  = g.addNode(ShaderNodeType::ScreenPosition, 16.0f, 26.0f);
    const auto nTile = g.addNode(ShaderNodeType::TilingAndOffset, 216.0f, 26.0f, "Scanline Frequency");
    g.nodesMut().back().inputs[1].defaultValue = {1.0f, 42.0f, 0.0f, 1.0f};
    const auto nFrac = g.addNode(ShaderNodeType::FractionNode, 416.0f, 26.0f, "Scanline Sawtooth");
    const auto nTint = g.addNode(ShaderNodeType::BlackboardProperty, 16.0f, 168.0f, "Prop: Hologram Cyan");
    g.nodesMut().back().stringParam = "_HoloTint";
    g.nodesMut().back().param0 = {0.08f, 0.92f, 1.0f, 1.0f};
    const auto nN    = g.addNode(ShaderNodeType::NormalVector, 16.0f, 318.0f);
    const auto nV    = g.addNode(ShaderNodeType::ViewDirection, 16.0f, 424.0f);
    const auto nRim  = g.addNode(ShaderNodeType::FresnelRim, 216.0f, 300.0f, "Glitch Rim");
    g.nodesMut().back().param0 = {1.0f, 0.22f, 0.86f, 2.2f};
    const auto nMast = g.addNode(ShaderNodeType::SciFiHologramMaster, 416.0f, 168.0f);

    g.connect(nPos, 0, nTile, 0);
    g.connect(nTile, 0, nFrac, 0);
    g.connect(nN, 0, nRim, 0);
    g.connect(nV, 0, nRim, 1);
    g.connect(nTint, 0, nMast, 0);
    g.connect(nFrac, 0, nMast, 1);
    g.connect(nRim, 0, nMast, 2);
    return g;
}

ShaderGraph ShaderGraph::makeSciFiPlasmaForcefieldPreset() {
    ShaderGraph g;
    g.name = "SciFi_PlasmaForcefieldHex";
    g.isSciFiCategory = true;
    g.addBlackboardProperty({"Shield Energy Color", "_ShieldColor", ShaderPinType::Vec4, {0.16f, 0.78f, 1.0f, 1.0f}, 0.0f, 2.0f, {}, true});

    const auto nUv   = g.addNode(ShaderNodeType::UV, 24.0f, 28.0f);
    const auto nVor  = g.addNode(ShaderNodeType::VoronoiNoise, 235.0f, 28.0f, "Hex Lattice Voronoi");
    g.nodesMut().back().param0 = {10.0f, 1.0f, 0.0f, 0.0f};
    const auto nN    = g.addNode(ShaderNodeType::NormalVector, 24.0f, 185.0f);
    const auto nV    = g.addNode(ShaderNodeType::ViewDirection, 24.0f, 290.0f);
    const auto nFres = g.addNode(ShaderNodeType::FresnelEffect, 235.0f, 210.0f, "Shield Grazing Rim");
    const auto nAdd  = g.addNode(ShaderNodeType::Add, 465.0f, 110.0f);
    const auto nCol  = g.addNode(ShaderNodeType::BlackboardProperty, 465.0f, 250.0f, "Prop: Shield Energy");
    g.nodesMut().back().stringParam = "_ShieldColor";
    g.nodesMut().back().param0 = {0.16f, 0.78f, 1.0f, 1.0f};
    // Interior plasma body so the dome never reads as an empty shell: base energy + hex edges + grazing rim
    const auto nBase = g.addNode(ShaderNodeType::ColorConst, 465.0f, -20.0f, "Plasma Body Energy");
    g.nodesMut().back().param0 = {0.42f, 0.42f, 0.42f, 1.0f};
    const auto nEner = g.addNode(ShaderNodeType::Add, 570.0f, 75.0f, "Edge + Rim + Body");
    const auto nMul  = g.addNode(ShaderNodeType::Multiply, 675.0f, 155.0f);
    const auto nMast = g.addNode(ShaderNodeType::URPUnlitMaster, 875.0f, 130.0f);

    g.connect(nUv, 0, nVor, 0);
    g.connect(nN, 0, nFres, 0);
    g.connect(nV, 0, nFres, 1);
    g.connect(nVor, 1, nAdd, 0);
    g.connect(nFres, 0, nAdd, 1);
    g.connect(nAdd, 0, nEner, 0);
    g.connect(nBase, 0, nEner, 1);
    g.connect(nEner, 0, nMul, 0);
    g.connect(nCol, 0, nMul, 1);
    g.connect(nMul, 0, nMast, 0);
    g.connect(nMul, 0, nMast, 1);
    return g;
}

ShaderGraph ShaderGraph::makeSciFiPhaseDissolvePreset() {
    ShaderGraph g;
    g.name = "SciFi_PhaseDissolveTeleport";
    g.isSciFiCategory = true;
    g.addBlackboardProperty({"Dissolve Cutoff", "_Cutoff", ShaderPinType::Float, {0.42f, 0.0f, 0.0f, 1.0f}, 0.0f, 1.0f, {}, true});
    g.addBlackboardProperty({"Edge Plasma Burn", "_EdgeGlow", ShaderPinType::Vec4, {1.0f, 0.42f, 0.08f, 1.0f}, 0.0f, 2.0f, {}, true});

    const auto nUv    = g.addNode(ShaderNodeType::UV, 24.0f, 26.0f);
    const auto nNoise = g.addNode(ShaderNodeType::GradientNoise, 235.0f, 26.0f, "Dissolve Noise FBM");
    const auto nCut   = g.addNode(ShaderNodeType::BlackboardProperty, 24.0f, 165.0f, "Prop: Dissolve Cutoff");
    g.nodesMut().back().stringParam = "_Cutoff";
    g.nodesMut().back().param0 = {0.42f, 0.0f, 0.0f, 1.0f};
    const auto nStep  = g.addNode(ShaderNodeType::StepNode, 460.0f, 75.0f, "Alpha Mask Step");
    const auto nBase  = g.addNode(ShaderNodeType::ColorConst, 460.0f, 210.0f, "Carbon Armor Albedo");
    g.nodesMut().back().param0 = {0.16f, 0.20f, 0.28f, 1.0f};
    const auto nGlow  = g.addNode(ShaderNodeType::BlackboardProperty, 460.0f, 330.0f, "Prop: Edge Plasma Burn");
    g.nodesMut().back().stringParam = "_EdgeGlow";
    g.nodesMut().back().param0 = {1.0f, 0.42f, 0.08f, 1.0f};
    const auto nMast  = g.addNode(ShaderNodeType::URPLitMaster, 720.0f, 140.0f);

    g.connect(nUv, 0, nNoise, 0);
    g.connect(nCut, 0, nStep, 0);
    g.connect(nNoise, 0, nStep, 1);
    g.connect(nBase, 0, nMast, 0);
    g.connect(nGlow, 0, nMast, 3);
    g.connect(nStep, 0, nMast, 5);
    return g;
}

// ============================================================================
// MaterialAsset & MaterialRegistry Implementation
// ============================================================================
Vec4 MaterialAsset::getPropertyOrDefault(const ShaderBlackboardProperty& prop) const noexcept {
    const auto it = propertyOverrides.find(prop.referenceName);
    return (it != propertyOverrides.end()) ? it->second : prop.value;
}

MaterialRegistry::MaterialRegistry() = default;

void MaterialRegistry::registerDefaults(const std::vector<ShaderGraph>& graphs) {
    materials_.clear();
    auto addDef = [&](const char* matName, const char* sgName, bool transp, Vec4 overridePrimary, const char* refKey) {
        MaterialAsset m{};
        m.uid = "uid://mat_" + std::to_string(nextUidCounter_++);
        m.name = matName;
        m.shaderGraphName = sgName;
        m.transparent = transp;
        if (refKey != nullptr && refKey[0] != '\0') {
            m.propertyOverrides[refKey] = overridePrimary;
        }
        materials_.push_back(std::move(m));
    };

    addDef("Mat_SakuraPorcelainSkin",   "SakuraToonSkin_SDF",             false, {1.0f, 0.80f, 0.74f, 1.0f}, "_BaseColor");
    addDef("Mat_CelestialIndigoHair",   "CelestialHair_KajiyaAngelRing",  false, {0.15f, 0.20f, 0.48f, 1.0f}, "_HairColor");
    addDef("Mat_CrimsonSpiritBlade",    "SpiritKatana_VoronoiAura",       false, {1.0f, 0.36f, 0.72f, 1.0f}, "_BladeColor");
    addDef("Mat_SciFiCyberHologram",    "SciFi_CyberHologramScanline",    true,  {0.08f, 0.94f, 1.0f, 1.0f}, "_HoloTint");
    addDef("Mat_SciFiHexForcefield",    "SciFi_PlasmaForcefieldHex",      true,  {0.20f, 0.82f, 1.0f, 1.0f}, "_ShieldColor");
    addDef("Mat_SciFiPhaseDissolve",    "SciFi_PhaseDissolveTeleport",    true,  {0.38f, 0.0f, 0.0f, 1.0f},  "_Cutoff");
    addDef("Mat_CampfireEmberFlipbook", "Nature_FireEmberFlipbook",       true,  {1.0f, 0.76f, 0.22f, 1.0f}, "_FireHotColor");
    addDef("Mat_ShrineLagoonWater",     "Stylized_WaterCausticsFoam",     false, {0.12f, 0.66f, 0.88f, 1.0f}, "_WaterTint");
    (void)graphs;
}

std::size_t MaterialRegistry::createMaterial(const std::string& name, const std::string& shaderGraphName) {
    MaterialAsset m{};
    m.uid = "uid://mat_" + std::to_string(nextUidCounter_++);
    m.name = name.empty() ? ("NewMaterial_" + std::to_string(materials_.size() + 1u)) : name;
    m.shaderGraphName = shaderGraphName;
    materials_.push_back(std::move(m));
    return materials_.size() - 1u;
}

MaterialAsset* MaterialRegistry::findByName(const std::string& name) noexcept {
    for (auto& m : materials_) {
        if (m.name == name) return &m;
    }
    return nullptr;
}

const MaterialAsset* MaterialRegistry::findByName(const std::string& name) const noexcept {
    for (const auto& m : materials_) {
        if (m.name == name) return &m;
    }
    return nullptr;
}

void MaterialRegistry::assignMaterialToEntity(std::uint32_t entityId, const std::string& materialName) {
    if (materialName.empty()) {
        entityMaterials_.erase(entityId);
    } else {
        entityMaterials_[entityId] = materialName;
    }
}

std::string MaterialRegistry::getEntityMaterialName(std::uint32_t entityId) const {
    const auto it = entityMaterials_.find(entityId);
    return (it != entityMaterials_.end()) ? it->second : std::string{};
}

void MaterialRegistry::shadeMeshWithMaterial(
    MeshData& mesh,
    const Mat4& worldTransform,
    const MaterialAsset& mat,
    const ShaderGraph& graph,
    Vec3 cameraWorldPos,
    Vec3 lightDir,
    float elapsedSeconds,
    const ImageData* optionalAtlas) {
    for (Vertex& v : mesh.vertices) {
        const Vec3 localP{v.position[0], v.position[1], v.position[2]};
        const Vec3 localN{v.normal[0], v.normal[1], v.normal[2]};
        const Vec4 wp4 = worldTransform * Vec4{localP.x, localP.y, localP.z, 1.0f};
        const Vec4 wn4 = worldTransform * Vec4{localN.x, localN.y, localN.z, 0.0f};
        const Vec3 wp{wp4.x, wp4.y, wp4.z};
        const Vec3 wn = normalize(Vec3{wn4.x, wn4.y, wn4.z});

        ShaderEvalContext ctx{};
        ctx.worldPos = wp;
        ctx.normal = wn;
        ctx.tangent = normalize(cross(wn, std::abs(wn.y) > 0.9f ? Vec3{1.0f, 0.0f, 0.0f} : Vec3{0.0f, 1.0f, 0.0f}));
        ctx.viewDir = normalize(cameraWorldPos - wp);
        ctx.lightDir = lightDir;
        ctx.uv = {v.uv[0], v.uv[1]};
        ctx.screenUV = {saturate(wp.x * 0.25f + 0.5f), saturate(wp.y * 0.25f + 0.2f)};
        ctx.time = elapsedSeconds;
        ctx.materialOverrides = &mat.propertyOverrides;
        ctx.boundSpriteAtlas = optionalAtlas;

        const Vec4 evaluated = graph.evaluateSurface(ctx);
        v.color[0] = clamp(evaluated.x * mat.emissionMultiplier, 0.0f, 2.5f);
        v.color[1] = clamp(evaluated.y * mat.emissionMultiplier, 0.0f, 2.5f);
        v.color[2] = clamp(evaluated.z * mat.emissionMultiplier, 0.0f, 2.5f);
        v.color[3] = saturate(evaluated.w);
    }
}

bool MaterialRegistry::saveMaterialsYaml(const std::string& path) const {
    try {
        const std::filesystem::path p(path);
        if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path());
        YAML::Emitter out;
        out << YAML::BeginMap;
        out << YAML::Key << "sakura_materials_version" << YAML::Value << "0.8.0";
        out << YAML::Key << "materials" << YAML::Value << YAML::BeginSeq;
        for (const auto& m : materials_) {
            out << YAML::BeginMap;
            out << YAML::Key << "uid" << YAML::Value << m.uid;
            out << YAML::Key << "name" << YAML::Value << m.name;
            out << YAML::Key << "shader_graph" << YAML::Value << m.shaderGraphName;
            out << YAML::Key << "transparent" << YAML::Value << m.transparent;
            out << YAML::Key << "double_sided" << YAML::Value << m.doubleSided;
            out << YAML::Key << "emission_multiplier" << YAML::Value << m.emissionMultiplier;
            out << YAML::Key << "overrides" << YAML::Value << YAML::BeginMap;
            for (const auto& kv : m.propertyOverrides) {
                out << YAML::Key << kv.first << YAML::Value << YAML::Flow << YAML::BeginSeq
                    << kv.second.x << kv.second.y << kv.second.z << kv.second.w << YAML::EndSeq;
            }
            out << YAML::EndMap;
            out << YAML::EndMap;
        }
        out << YAML::EndSeq;
        out << YAML::EndMap;
        std::ofstream f(path);
        if (!f) return false;
        f << out.c_str() << "\n";
        return true;
    } catch (...) {
        return false;
    }
}

bool MaterialRegistry::loadMaterialsYaml(const std::string& path) {
    try {
        if (!std::filesystem::exists(path)) return false;
        const YAML::Node root = YAML::LoadFile(path);
        const YAML::Node seq = root["materials"];
        if (!seq || !seq.IsSequence()) return false;
        materials_.clear();
        for (const auto& item : seq) {
            MaterialAsset m{};
            m.uid = item["uid"].as<std::string>("uid://mat_loaded");
            m.name = item["name"].as<std::string>("LoadedMaterial");
            m.shaderGraphName = item["shader_graph"].as<std::string>("SakuraToonSkin_SDF");
            m.transparent = item["transparent"].as<bool>(false);
            m.doubleSided = item["double_sided"].as<bool>(false);
            m.emissionMultiplier = item["emission_multiplier"].as<float>(1.0f);
            if (const YAML::Node ov = item["overrides"]; ov && ov.IsMap()) {
                for (auto it = ov.begin(); it != ov.end(); ++it) {
                    const std::string k = it->first.as<std::string>();
                    const auto v = it->second;
                    if (v.IsSequence() && v.size() >= 4u) {
                        m.propertyOverrides[k] = {v[0].as<float>(), v[1].as<float>(), v[2].as<float>(), v[3].as<float>()};
                    }
                }
            }
            materials_.push_back(std::move(m));
        }
        return !materials_.empty();
    } catch (...) {
        return false;
    }
}

} // namespace sakura
