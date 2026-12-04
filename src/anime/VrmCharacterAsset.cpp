#include "sakura/anime/VrmCharacterAsset.hpp"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_PSD
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#endif
#include "stb_image.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <unordered_map>

namespace sakura::anime {

namespace {

// Minimal, fast recursive JSON value DOM for GLB/VRM 0.0 & 1.0 headers
struct JsonVal {
    enum class Type : std::uint8_t { Null, Bool, Number, String, Array, Object } type = Type::Null;
    bool b = false;
    double num = 0.0;
    std::string str;
    std::vector<JsonVal> arr;
    std::map<std::string, JsonVal> obj;

    bool isNull() const noexcept { return type == Type::Null; }
    bool isObj() const noexcept { return type == Type::Object; }
    bool isArr() const noexcept { return type == Type::Array; }
    int asInt(int def = -1) const noexcept { return type == Type::Number ? static_cast<int>(std::llround(num)) : def; }
    float asFloat(float def = 0.0f) const noexcept { return type == Type::Number ? static_cast<float>(num) : def; }
    bool asBool(bool def = false) const noexcept { return type == Type::Bool ? b : def; }
    const std::string& asStr() const noexcept {
        static const std::string kEmpty;
        return type == Type::String ? str : kEmpty;
    }
    const JsonVal& operator[](const char* key) const noexcept {
        static const JsonVal kNull;
        if (type != Type::Object) return kNull;
        auto it = obj.find(key);
        return it != obj.end() ? it->second : kNull;
    }
    const JsonVal& at(std::size_t idx) const noexcept {
        static const JsonVal kNull;
        return (type == Type::Array && idx < arr.size()) ? arr[idx] : kNull;
    }
    std::size_t size() const noexcept {
        if (type == Type::Array) return arr.size();
        if (type == Type::Object) return obj.size();
        return 0u;
    }
};

class JsonParser {
public:
    explicit JsonParser(const char* src, std::size_t len) : s_(src), n_(len) {}

    JsonVal parse() {
        skipWs();
        return parseVal();
    }

private:
    const char* s_;
    std::size_t n_;
    std::size_t i_ = 0u;

    void skipWs() noexcept {
        while (i_ < n_ && (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\r' || s_[i_] == '\n')) ++i_;
    }

    std::string parseString() {
        std::string out;
        if (i_ >= n_ || s_[i_] != '"') return out;
        ++i_;
        while (i_ < n_) {
            char c = s_[i_++];
            if (c == '"') break;
            if (c == '\\' && i_ < n_) {
                char esc = s_[i_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        if (i_ + 4u <= n_) i_ += 4u;
                        out.push_back('?');
                        break;
                    }
                    default: out.push_back(esc); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return out;
    }

    JsonVal parseVal() {
        skipWs();
        JsonVal v;
        if (i_ >= n_) return v;
        const char c = s_[i_];
        if (c == '{') {
            v.type = JsonVal::Type::Object;
            ++i_;
            skipWs();
            if (i_ < n_ && s_[i_] == '}') { ++i_; return v; }
            while (i_ < n_) {
                skipWs();
                std::string k = parseString();
                skipWs();
                if (i_ < n_ && s_[i_] == ':') ++i_;
                v.obj.emplace(std::move(k), parseVal());
                skipWs();
                if (i_ < n_ && s_[i_] == ',') { ++i_; continue; }
                if (i_ < n_ && s_[i_] == '}') { ++i_; break; }
                break;
            }
        } else if (c == '[') {
            v.type = JsonVal::Type::Array;
            ++i_;
            skipWs();
            if (i_ < n_ && s_[i_] == ']') { ++i_; return v; }
            while (i_ < n_) {
                v.arr.push_back(parseVal());
                skipWs();
                if (i_ < n_ && s_[i_] == ',') { ++i_; continue; }
                if (i_ < n_ && s_[i_] == ']') { ++i_; break; }
                break;
            }
        } else if (c == '"') {
            v.type = JsonVal::Type::String;
            v.str = parseString();
        } else if (c == 't' && i_ + 4u <= n_ && std::memcmp(s_ + i_, "true", 4) == 0) {
            v.type = JsonVal::Type::Bool;
            v.b = true;
            i_ += 4u;
        } else if (c == 'f' && i_ + 5u <= n_ && std::memcmp(s_ + i_, "false", 5) == 0) {
            v.type = JsonVal::Type::Bool;
            v.b = false;
            i_ += 5u;
        } else if (c == 'n' && i_ + 4u <= n_ && std::memcmp(s_ + i_, "null", 4) == 0) {
            i_ += 4u;
        } else {
            v.type = JsonVal::Type::Number;
            char* endPtr = nullptr;
            v.num = std::strtod(s_ + i_, &endPtr);
            if (endPtr != nullptr && endPtr > s_ + i_) {
                i_ = static_cast<std::size_t>(endPtr - s_);
            } else {
                ++i_;
            }
        }
        return v;
    }
};

float srgbByteToLinear(std::uint8_t u) noexcept {
    const float s = static_cast<float>(u) * (1.0f / 255.0f);
    return (s <= 0.04045f) ? (s / 12.92f) : std::pow((s + 0.055f) / 1.055f, 2.4f);
}

std::string toLowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

VrmSurfaceCategory classifyVrmMaterial(const std::string& matName) {
    const std::string low = toLowerAscii(matName);
    if (low.find("eyehighlight") != std::string::npos || low.find("eyeextra") != std::string::npos)
        return VrmSurfaceCategory::EyeHighlight;
    if (low.find("eyeiris") != std::string::npos || (low.find("eye") != std::string::npos && low.find("white") == std::string::npos))
        return VrmSurfaceCategory::EyeIris;
    if (low.find("eyewhite") != std::string::npos)
        return VrmSurfaceCategory::EyeWhite;
    if (low.find("facebrow") != std::string::npos || low.find("brow") != std::string::npos)
        return VrmSurfaceCategory::FaceBrow;
    if (low.find("eyelash") != std::string::npos || low.find("eyeline") != std::string::npos || low.find("mastuge") != std::string::npos)
        return VrmSurfaceCategory::FaceLashLine;
    if (low.find("facemouth") != std::string::npos || low.find("mouth") != std::string::npos)
        return VrmSurfaceCategory::FaceMouth;
    if (low.find("face") != std::string::npos && low.find("skin") != std::string::npos)
        return VrmSurfaceCategory::FaceSkin;
    if (low.find("body") != std::string::npos && low.find("skin") != std::string::npos)
        return VrmSurfaceCategory::BodySkin;
    if (low.find("hairback") != std::string::npos)
        return VrmSurfaceCategory::HairBack;
    if (low.find("hair") != std::string::npos)
        return VrmSurfaceCategory::HairFrontBang;
    if (low.find("cloth") != std::string::npos || low.find("tops") != std::string::npos ||
        low.find("bottom") != std::string::npos || low.find("shoe") != std::string::npos ||
        low.find("wear") != std::string::npos || low.find("onepiece") != std::string::npos)
        return VrmSurfaceCategory::Cloth;
    return VrmSurfaceCategory::Generic;
}

bool mapPresetString(const std::string& key, ExpressionPreset& outPreset) {
    const std::string k = toLowerAscii(key);
    if (k == "a" || k == "aa") { outPreset = ExpressionPreset::Aa; return true; }
    if (k == "i" || k == "ih") { outPreset = ExpressionPreset::Ih; return true; }
    if (k == "u" || k == "ou" || k == "uu") { outPreset = ExpressionPreset::Ou; return true; }
    if (k == "e" || k == "ee") { outPreset = ExpressionPreset::Ee; return true; }
    if (k == "o" || k == "oh") { outPreset = ExpressionPreset::Oh; return true; }
    if (k == "blink") { outPreset = ExpressionPreset::Blink; return true; }
    if (k == "blink_l" || k == "blinkleft") { outPreset = ExpressionPreset::BlinkLeft; return true; }
    if (k == "blink_r" || k == "blinkright") { outPreset = ExpressionPreset::BlinkRight; return true; }
    if (k == "joy" || k == "happy") { outPreset = ExpressionPreset::Happy; return true; }
    if (k == "angry") { outPreset = ExpressionPreset::Angry; return true; }
    if (k == "sorrow" || k == "sad") { outPreset = ExpressionPreset::Sad; return true; }
    if (k == "fun" || k == "relaxed") { outPreset = ExpressionPreset::Relaxed; return true; }
    if (k == "surprised") { outPreset = ExpressionPreset::Surprised; return true; }
    return false;
}

struct QuantPosKey {
    std::int32_t x, y, z;
    bool operator==(const QuantPosKey& o) const noexcept { return x == o.x && y == o.y && z == o.z; }
};

struct QuantPosHash {
    std::size_t operator()(const QuantPosKey& k) const noexcept {
        std::size_t h = static_cast<std::size_t>(static_cast<std::uint32_t>(k.x)) * 73856093u;
        h ^= static_cast<std::size_t>(static_cast<std::uint32_t>(k.y)) * 19349663u;
        h ^= static_cast<std::size_t>(static_cast<std::uint32_t>(k.z)) * 83492791u;
        return h;
    }
};

} // namespace

Vec4 VrmTextureRGBA::sampleBilinear(Vec2 uv, bool decodeSrgbToLinear) const noexcept {
    if (!valid()) return {1.0f, 1.0f, 1.0f, 1.0f};
    float u = uv.x - std::floor(uv.x);
    float v = uv.y - std::floor(uv.y);
    if (u < 0.0f) u += 1.0f;
    if (v < 0.0f) v += 1.0f;

    const float fx = u * static_cast<float>(width - 1u);
    const float fy = v * static_cast<float>(height - 1u);
    const std::uint32_t x0 = static_cast<std::uint32_t>(fx);
    const std::uint32_t y0 = static_cast<std::uint32_t>(fy);
    const std::uint32_t x1 = std::min(x0 + 1u, width - 1u);
    const std::uint32_t y1 = std::min(y0 + 1u, height - 1u);
    const float tx = fx - static_cast<float>(x0);
    const float ty = fy - static_cast<float>(y0);

    auto fetch = [&](std::uint32_t x, std::uint32_t y) -> Vec4 {
        const std::size_t idx = (static_cast<std::size_t>(y) * width + x) * 4u;
        const float a = static_cast<float>(pixels[idx + 3u]) * (1.0f / 255.0f);
        if (decodeSrgbToLinear && srgb) {
            return {srgbByteToLinear(pixels[idx + 0u]),
                    srgbByteToLinear(pixels[idx + 1u]),
                    srgbByteToLinear(pixels[idx + 2u]),
                    a};
        }
        return {static_cast<float>(pixels[idx + 0u]) * (1.0f / 255.0f),
                static_cast<float>(pixels[idx + 1u]) * (1.0f / 255.0f),
                static_cast<float>(pixels[idx + 2u]) * (1.0f / 255.0f),
                a};
    };

    const Vec4 c00 = fetch(x0, y0);
    const Vec4 c10 = fetch(x1, y0);
    const Vec4 c01 = fetch(x0, y1);
    const Vec4 c11 = fetch(x1, y1);
    const Vec4 top = mix(c00, c10, tx);
    const Vec4 bot = mix(c01, c11, tx);
    return mix(top, bot, ty);
}

// Feature #1: Artist-Authored 256x256 2D SDF Face Light-Threshold Texture
SdfFaceThresholdMap SdfFaceThresholdMap::createAnimeAuthoringPreset(std::uint32_t resolution) {
    SdfFaceThresholdMap m;
    m.width = std::max(32u, resolution);
    m.height = std::max(32u, resolution);
    m.texels.resize(static_cast<std::size_t>(m.width) * m.height, 0.5f);

    // Convention:
    // u in [0, 1]: 0 = shadow-side ear, 0.5 = nose symmetry plane, 1.0 = light-side ear
    // v in [0, 1]: 0 = top of forehead, 0.42 = eyes/brow socket, 0.56 = nose tip, 0.74 = mouth, 1.0 = chin
    // Higher texel value = stays lit longer even at grazing/back sun angles; lower = enters shadow earlier.
    for (std::uint32_t y = 0; y < m.height; ++y) {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(m.height);
        for (std::uint32_t x = 0; x < m.width; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(m.width);
            const float sx = (u - 0.5f) * 2.0f; // [-1..+1], positive = light side

            // 1. Base cylindrical anime cheek gradient (Genshin/Honkai crescent cheek shadow!)
            float val = 0.50f + 0.43f * sx;

            // 2. Rounded cheek highlight bulge on the lit cheek & iconic curved crescent shadow on the far cheek
            const float cheekY = (v - 0.58f) / 0.24f;
            const float litCheekDist = std::sqrt(std::pow((sx - 0.42f) / 0.46f, 2.0f) + cheekY * cheekY);
            const float litCheek = std::max(0.0f, 1.0f - litCheekDist);
            val += litCheek * litCheek * 0.14f;

            // Far-side Genshin triangular/crescent cheek light patch (Rembrandt anime cheek triangle!)
            const float farCheekDist = std::sqrt(std::pow((sx + 0.36f) / 0.28f, 2.0f) + std::pow((v - 0.55f) / 0.17f, 2.0f));
            const float rembrandtPatch = std::max(0.0f, 1.0f - farCheekDist);
            val += rembrandtPatch * 0.11f;

            // 3. Sharp anime nose cast shadow on the far side of the nose bridge (sx in [-0.22, 0.0], v in [0.42, 0.62])
            if (sx < 0.02f && sx > -0.24f && v > 0.38f && v < 0.64f) {
                const float ny = (v - 0.52f) / 0.11f;
                const float noseWing = (1.0f - saturate(std::abs(ny))) * (1.0f - saturate(std::abs(sx + 0.09f) / 0.13f));
                val -= noseWing * 0.22f;
            }
            // Lit nose ridge highlight on the near side
            if (sx >= -0.02f && sx < 0.14f && v > 0.40f && v < 0.60f) {
                val += (1.0f - std::abs(sx - 0.04f) / 0.10f) * 0.08f;
            }

            // 4. Subtle brow-ridge eye-socket & under-lip / chin contour bias
            const float eyeSocket = std::exp(-std::pow((v - 0.40f) / 0.065f, 2.0f)) *
                                    std::exp(-std::pow((std::abs(sx) - 0.42f) / 0.24f, 2.0f));
            val -= eyeSocket * 0.09f;

            if (v > 0.78f) {
                val -= smoothstep(0.78f, 1.0f, v) * 0.14f;
            }

            m.texels[static_cast<std::size_t>(y) * m.width + x] = std::clamp(val, 0.02f, 0.98f);
        }
    }
    return m;
}

float SdfFaceThresholdMap::sampleBilinear(float u, float v) const noexcept {
    if (texels.empty() || width == 0u || height == 0u) return 0.5f;
    u = std::clamp(u, 0.0f, 1.0f);
    v = std::clamp(v, 0.0f, 1.0f);
    const float fx = u * static_cast<float>(width - 1u);
    const float fy = v * static_cast<float>(height - 1u);
    const std::uint32_t x0 = static_cast<std::uint32_t>(fx);
    const std::uint32_t y0 = static_cast<std::uint32_t>(fy);
    const std::uint32_t x1 = std::min(x0 + 1u, width - 1u);
    const std::uint32_t y1 = std::min(y0 + 1u, height - 1u);
    const float tx = fx - static_cast<float>(x0);
    const float ty = fy - static_cast<float>(y0);

    const float s00 = texels[static_cast<std::size_t>(y0) * width + x0];
    const float s10 = texels[static_cast<std::size_t>(y0) * width + x1];
    const float s01 = texels[static_cast<std::size_t>(y1) * width + x0];
    const float s11 = texels[static_cast<std::size_t>(y1) * width + x1];
    return lerp(lerp(s00, s10, tx), lerp(s01, s11, tx), ty);
}

float SdfFaceThresholdMap::evaluateShadow(Vec3 worldPos, Vec3 headCenter, Vec3 headForward, Vec3 headRight,
                                          Vec3 lightDir, float softness, float faceRadiusX,
                                          float faceHalfHeight) const noexcept {
    const Vec3 F = normalize(Vec3{headForward.x, 0.0f, headForward.z} + Vec3{0.0f, 0.0f, 1.0e-5f});
    const Vec3 R = normalize(Vec3{headRight.x, 0.0f, headRight.z} + Vec3{1.0e-5f, 0.0f, 0.0f});
    const Vec3 Lxz = normalize(Vec3{lightDir.x, 0.0f, lightDir.z} + Vec3{0.0f, 0.0f, 1.0e-5f});

    const float fDotL = std::clamp(dot(F, Lxz), -1.0f, 1.0f);
    const float rDotL = dot(R, Lxz);

    const Vec3 rel = worldPos - headCenter;
    const float localX = dot(rel, R) / std::max(faceRadiusX, 0.02f); // [-1..+1]
    const float localY = rel.y / std::max(faceHalfHeight, 0.02f);    // [+1 top .. -1 chin]

    // Flip horizontal coordinate when light comes from left vs right
    const float signedX = (rDotL >= 0.0f) ? localX : -localX;
    const float u = std::clamp(0.5f + 0.5f * signedX, 0.0f, 1.0f);
    const float v = std::clamp(0.5f - 0.5f * localY, 0.0f, 1.0f);

    const float sdfVal = sampleBilinear(u, v);
    // Light elevation slightly biases threshold so high noon softly lifts cheek shadows
    const float elevBias = std::clamp(lightDir.y * 0.10f, -0.08f, 0.12f);
    const float threshold = std::clamp(0.50f - 0.48f * fDotL - elevBias, 0.03f, 0.97f);
    const float s = std::max(softness, 0.008f);
    return smoothstep(threshold - s, threshold + s, sdfVal);
}

// Feature #5: Per-Vertex Smooth-Normal Baking + Vertex-Color Outline Channel Masks
void bakeSmoothOutlineNormalsAndMasks(const std::vector<Vertex>& vertices,
                                      const std::vector<std::uint32_t>& indices,
                                      std::vector<Vec3>& outSmoothNormals,
                                      std::vector<Vec3>& outOutlineMasks,
                                      const VrmTextureRGBA* outlineWidthMaskTex) {
    const std::size_t nVerts = vertices.size();
    outSmoothNormals.assign(nVerts, Vec3{0.0f, 0.0f, 0.0f});
    outOutlineMasks.assign(nVerts, Vec3{1.0f, 0.0008f, 0.0f});
    if (nVerts == 0u) return;

    // 1. Accumulate area-weighted face normals per vertex AND weld across coincident positions
    std::vector<Vec3> localAccum(nVerts, Vec3{0.0f, 0.0f, 0.0f});
    for (std::size_t i = 0; i + 2u < indices.size(); i += 3u) {
        const std::uint32_t i0 = indices[i + 0u];
        const std::uint32_t i1 = indices[i + 1u];
        const std::uint32_t i2 = indices[i + 2u];
        if (i0 >= nVerts || i1 >= nVerts || i2 >= nVerts) continue;
        const Vec3 p0{vertices[i0].position[0], vertices[i0].position[1], vertices[i0].position[2]};
        const Vec3 p1{vertices[i1].position[0], vertices[i1].position[1], vertices[i1].position[2]};
        const Vec3 p2{vertices[i2].position[0], vertices[i2].position[1], vertices[i2].position[2]};
        const Vec3 fn = cross(p1 - p0, p2 - p0); // Area-weighted!
        localAccum[i0] += fn;
        localAccum[i1] += fn;
        localAccum[i2] += fn;
    }

    std::unordered_map<QuantPosKey, Vec3, QuantPosHash> weldedMap;
    weldedMap.reserve(nVerts);
    auto makeKey = [](const Vertex& v) -> QuantPosKey {
        return {
            static_cast<std::int32_t>(std::llround(v.position[0] * 25000.0f)),
            static_cast<std::int32_t>(std::llround(v.position[1] * 25000.0f)),
            static_cast<std::int32_t>(std::llround(v.position[2] * 25000.0f))};
    };

    for (std::size_t i = 0; i < nVerts; ++i) {
        Vec3 n = localAccum[i];
        if (dot(n, n) < 1.0e-12f) {
            n = {vertices[i].normal[0], vertices[i].normal[1], vertices[i].normal[2]};
        }
        weldedMap[makeKey(vertices[i])] += normalize(n);
    }

    for (std::size_t i = 0; i < nVerts; ++i) {
        const Vec3 w = weldedMap[makeKey(vertices[i])];
        if (dot(w, w) > 1.0e-10f) {
            outSmoothNormals[i] = normalize(w);
        } else {
            outSmoothNormals[i] = normalize(Vec3{vertices[i].normal[0], vertices[i].normal[1], vertices[i].normal[2]});
        }

        // Bake R/G/B vertex channel masks:
        // R = outline width mask (from _OutlineWidthTexture if available, otherwise vertex.color[0])
        // G = Z-offset bias for inner linework
        // B = shadow threshold bias (ambient crease darkening)
        float widthMask = 1.0f;
        if (outlineWidthMaskTex != nullptr && outlineWidthMaskTex->valid()) {
            const Vec4 m = outlineWidthMaskTex->sampleBilinear({vertices[i].uv[0], vertices[i].uv[1]}, false);
            widthMask = std::clamp(m.x, 0.12f, 1.0f);
        }
        const float zBias = 0.0009f;
        const float shadowBias = (vertices[i].normal[1] < -0.35f) ? 0.12f : 0.0f; // Under-chin / downward crease bias
        outOutlineMasks[i] = {widthMask, zBias, shadowBias};
    }
}

// Feature #6: Guilty Gear Camera-Axis Limb Perspective-Foreshortening Matrix
Mat4 ArcSysBoneSmearModifier::computeCameraForeshorteningMatrix(Vec3 boneWorldPos, Vec3 cameraWorldPos,
                                                                float depthScale, float orthoScale) noexcept {
    const Vec3 toCam = cameraWorldPos - boneWorldPos;
    const float dist = length(toCam);
    if (dist < 1.0e-4f) return Mat4::identity();
    const Vec3 c = toCam * (1.0f / dist);

    // M = orthoScale * I + (depthScale - orthoScale) * (c outerProduct c) translated around boneWorldPos
    const float k = depthScale - orthoScale;
    Mat4 S = Mat4::identity();
    S(0, 0) = orthoScale + k * c.x * c.x;
    S(0, 1) = k * c.x * c.y;
    S(0, 2) = k * c.x * c.z;
    S(1, 0) = k * c.y * c.x;
    S(1, 1) = orthoScale + k * c.y * c.y;
    S(1, 2) = k * c.y * c.z;
    S(2, 0) = k * c.z * c.x;
    S(2, 1) = k * c.z * c.y;
    S(2, 2) = orthoScale + k * c.z * c.z;
    return translation(boneWorldPos) * S * translation(-boneWorldPos);
}

std::string VrmCharacterAsset::resolveDefaultVrmPath() {
    const std::array<const char*, 5> candidates{{
        "assets/models/Victoria_Rubin.vrm",
        "../assets/models/Victoria_Rubin.vrm",
        "../../assets/models/Victoria_Rubin.vrm",
        "/home/user/SakuraEngine/assets/models/Victoria_Rubin.vrm",
        "Victoria_Rubin.vrm"}};
    for (const char* c : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(c, ec)) {
            return c;
        }
    }
    return "assets/models/Victoria_Rubin.vrm";
}

bool VrmCharacterAsset::loadFromFile(const std::string& path) {
    loaded = false;
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return false;
    const std::streamsize totalSize = file.tellg();
    if (totalSize < 28) return false;
    file.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(totalSize));
    if (!file.read(reinterpret_cast<char*>(bytes.data()), totalSize)) return false;

    std::uint32_t magic = 0, version = 0, fileLen = 0;
    std::memcpy(&magic, bytes.data(), 4);
    std::memcpy(&version, bytes.data() + 4, 4);
    std::memcpy(&fileLen, bytes.data() + 8, 4);
    if (magic != 0x46546C67u || version != 2u) return false; // "glTF" v2

    std::size_t offset = 12u;
    const char* jsonPtr = nullptr;
    std::size_t jsonLen = 0u;
    const std::uint8_t* binPtr = nullptr;
    std::size_t binLen = 0u;

    while (offset + 8u <= bytes.size()) {
        std::uint32_t chunkLen = 0, chunkType = 0;
        std::memcpy(&chunkLen, bytes.data() + offset, 4);
        std::memcpy(&chunkType, bytes.data() + offset + 4, 4);
        offset += 8u;
        if (offset + chunkLen > bytes.size()) break;
        if (chunkType == 0x4E4F534Au) { // JSON
            jsonPtr = reinterpret_cast<const char*>(bytes.data() + offset);
            jsonLen = chunkLen;
        } else if (chunkType == 0x004E4942u) { // BIN
            binPtr = bytes.data() + offset;
            binLen = chunkLen;
        }
        offset += chunkLen;
    }
    if (jsonPtr == nullptr || binPtr == nullptr) return false;

    JsonParser parser(jsonPtr, jsonLen);
    const JsonVal root = parser.parse();
    if (!root.isObj()) return false;

    sourcePath = path;
    sdfFaceMap = SdfFaceThresholdMap::createAnimeAuthoringPreset(256u);

    const JsonVal& bufferViews = root["bufferViews"];
    const JsonVal& accessors = root["accessors"];
    const JsonVal& gltfTextures = root["textures"];
    const JsonVal& gltfImages = root["images"];
    const JsonVal& gltfMaterials = root["materials"];
    const JsonVal& extVrm0 = root["extensions"]["VRM"];
    const JsonVal& extVrm1 = root["extensions"]["VRMC_vrm"];

    facesNegativeZInRest = !extVrm0.isNull(); // VRM 0.0 faces -Z; VRM 1.0 faces +Z
    if (!extVrm0.isNull()) {
        if (!extVrm0["meta"]["title"].asStr().empty()) title = extVrm0["meta"]["title"].asStr();
        if (!extVrm0["meta"]["licenseName"].asStr().empty()) licenseName = extVrm0["meta"]["licenseName"].asStr();
    } else if (!extVrm1.isNull()) {
        if (!extVrm1["meta"]["name"].asStr().empty()) title = extVrm1["meta"]["name"].asStr();
        licenseName = "VRM-1.0";
    }

    auto texIndexToImageIndex = [&](int texIdx) -> int {
        if (texIdx < 0 || static_cast<std::size_t>(texIdx) >= gltfTextures.size()) return -1;
        return gltfTextures.at(static_cast<std::size_t>(texIdx))["source"].asInt(-1);
    };

    // 1. Decode Embedded PNG/JPEG Images via stb_image
    textures.clear();
    textures.resize(gltfImages.size());
    for (std::size_t i = 0; i < gltfImages.size(); ++i) {
        const JsonVal& im = gltfImages.at(i);
        textures[i].name = im["name"].asStr();
        const int bvIdx = im["bufferView"].asInt(-1);
        if (bvIdx < 0 || static_cast<std::size_t>(bvIdx) >= bufferViews.size()) continue;
        const JsonVal& bv = bufferViews.at(static_cast<std::size_t>(bvIdx));
        const std::size_t byteOff = static_cast<std::size_t>(bv["byteOffset"].asInt(0));
        const std::size_t byteLen = static_cast<std::size_t>(bv["byteLength"].asInt(0));
        if (byteOff + byteLen > binLen || byteLen == 0u) continue;

        // Skip decoding huge 2MB UI thumbnail to keep startup snappy unless needed
        const std::string lowName = toLowerAscii(textures[i].name);
        if (lowName == "thumbnail" && byteLen > 500000u) continue;

        int w = 0, h = 0, comp = 0;
        stbi_uc* decoded = stbi_load_from_memory(binPtr + byteOff, static_cast<int>(byteLen), &w, &h, &comp, 4);
        if (decoded != nullptr && w > 0 && h > 0) {
            textures[i].width = static_cast<std::uint32_t>(w);
            textures[i].height = static_cast<std::uint32_t>(h);
            const bool isLinearMask = (lowName.find("_nml") != std::string::npos ||
                                       lowName.find("_out") != std::string::npos ||
                                       lowName.find("_spe") != std::string::npos);
            textures[i].srgb = !isLinearMask;
            textures[i].pixels.assign(decoded, decoded + static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u);
            stbi_image_free(decoded);
        }
    }

    // 2. Parse VRM / MToon & glTF Materials
    materials.clear();
    materials.resize(gltfMaterials.size());
    const JsonVal& vrmMatProps = extVrm0["materialProperties"];
    for (std::size_t i = 0; i < gltfMaterials.size(); ++i) {
        const JsonVal& gm = gltfMaterials.at(i);
        VrmMaterialInfo& dst = materials[i];
        dst.name = gm["name"].asStr();
        dst.category = classifyVrmMaterial(dst.name);
        dst.doubleSided = gm["doubleSided"].asBool(false);
        const std::string am = gm["alphaMode"].asStr();
        if (am == "MASK") dst.alphaMode = VrmAlphaMode::Mask;
        else if (am == "BLEND") dst.alphaMode = VrmAlphaMode::Blend;
        else dst.alphaMode = VrmAlphaMode::Opaque;
        dst.alphaCutoff = gm["alphaCutoff"].asFloat(0.5f);

        const JsonVal& pbr = gm["pbrMetallicRoughness"];
        if (!pbr["baseColorTexture"].isNull()) {
            dst.baseTextureIndex = texIndexToImageIndex(pbr["baseColorTexture"]["index"].asInt(-1));
        }
        if (pbr["baseColorFactor"].size() == 4u) {
            dst.baseColor = {
                pbr["baseColorFactor"].at(0).asFloat(1.0f),
                pbr["baseColorFactor"].at(1).asFloat(1.0f),
                pbr["baseColorFactor"].at(2).asFloat(1.0f),
                pbr["baseColorFactor"].at(3).asFloat(1.0f)};
        }

        // Apply VRM 0.0 MToon materialProperties
        if (i < vrmMatProps.size()) {
            const JsonVal& mp = vrmMatProps.at(i);
            const JsonVal& tp = mp["textureProperties"];
            const JsonVal& vp = mp["vectorProperties"];
            const JsonVal& fp = mp["floatProperties"];
            if (!tp["_MainTex"].isNull()) dst.baseTextureIndex = texIndexToImageIndex(tp["_MainTex"].asInt(-1));
            if (!tp["_ShadeTexture"].isNull()) dst.shadeTextureIndex = texIndexToImageIndex(tp["_ShadeTexture"].asInt(-1));
            if (!tp["_SphereAdd"].isNull()) {
                const int mcImg = texIndexToImageIndex(tp["_SphereAdd"].asInt(-1));
                if (mcImg >= 0 && static_cast<std::size_t>(mcImg) < textures.size() &&
                    toLowerAscii(textures[static_cast<std::size_t>(mcImg)].name).find("noneblack") == std::string::npos) {
                    dst.matcapTextureIndex = mcImg;
                }
            }
            if (!tp["_EmissionMap"].isNull()) {
                const int spImg = texIndexToImageIndex(tp["_EmissionMap"].asInt(-1));
                if (spImg >= 0 && static_cast<std::size_t>(spImg) < textures.size() &&
                    toLowerAscii(textures[static_cast<std::size_t>(spImg)].name).find("_spe") != std::string::npos) {
                    dst.specularNoiseTexIndex = spImg;
                }
            }
            if (!tp["_OutlineWidthTexture"].isNull()) {
                dst.outlineWidthTexIndex = texIndexToImageIndex(tp["_OutlineWidthTexture"].asInt(-1));
            }
            if (vp["_Color"].size() >= 3u) {
                dst.baseColor = {vp["_Color"].at(0).asFloat(1.0f), vp["_Color"].at(1).asFloat(1.0f),
                                 vp["_Color"].at(2).asFloat(1.0f), vp["_Color"].at(3).asFloat(1.0f)};
            }
            if (vp["_ShadeColor"].size() >= 3u) {
                dst.shadeColor = {vp["_ShadeColor"].at(0).asFloat(0.88f), vp["_ShadeColor"].at(1).asFloat(0.78f),
                                  vp["_ShadeColor"].at(2).asFloat(0.82f), 1.0f};
            }
            if (vp["_OutlineColor"].size() >= 3u) {
                dst.outlineColor = {vp["_OutlineColor"].at(0).asFloat(0.24f), vp["_OutlineColor"].at(1).asFloat(0.09f),
                                    vp["_OutlineColor"].at(2).asFloat(0.12f), 1.0f};
            }
            if (!fp["_Cutoff"].isNull()) dst.alphaCutoff = fp["_Cutoff"].asFloat(0.5f);
            if (!fp["_OutlineWidth"].isNull()) {
                // Unity MToon _OutlineWidth is in centimeters (e.g. 0.075 .. 0.18 -> ~0.75mm .. 1.8mm)
                dst.outlineWidthMeters = std::clamp(fp["_OutlineWidth"].asFloat(0.12f) * 0.011f, 0.0004f, 0.0026f);
            }
            if (!fp["_ShadeShift"].isNull()) dst.shadeShift = fp["_ShadeShift"].asFloat(-0.15f);
            if (!fp["_ShadeToony"].isNull()) dst.shadeToony = fp["_ShadeToony"].asFloat(0.88f);
            if (!fp["_IndirectLightIntensity"].isNull()) {
                dst.giEqualization = std::clamp(1.0f - fp["_IndirectLightIntensity"].asFloat(0.14f), 0.0f, 1.0f);
            }
            if (vp["_RimColor"].size() >= 3u) {
                dst.parametricRimColor = {vp["_RimColor"].at(0).asFloat(0.95f),
                                          vp["_RimColor"].at(1).asFloat(0.76f),
                                          vp["_RimColor"].at(2).asFloat(0.88f)};
            }
            if (!fp["_RimFresnelPower"].isNull()) dst.parametricRimFresnelPower = std::max(0.5f, fp["_RimFresnelPower"].asFloat(4.2f));
            if (!fp["_RimLift"].isNull()) dst.parametricRimLift = fp["_RimLift"].asFloat(0.03f);
            if (!fp["_RimLightingMix"].isNull()) dst.rimLightingMix = std::clamp(fp["_RimLightingMix"].asFloat(0.65f), 0.0f, 1.0f);
            if (!fp["_UvAnimScrollX"].isNull()) dst.uvScrollSpeedX = fp["_UvAnimScrollX"].asFloat(0.0f);
            if (!fp["_UvAnimScrollY"].isNull()) dst.uvScrollSpeedY = fp["_UvAnimScrollY"].asFloat(0.0f);
            if (!fp["_UvAnimRotation"].isNull()) dst.uvRotationSpeed = fp["_UvAnimRotation"].asFloat(0.0f);
            if (!fp["_OutlineWidthMode"].isNull()) dst.outlineWidthMode = static_cast<std::uint8_t>(std::clamp(fp["_OutlineWidthMode"].asInt(1), 0, 2));
            if (!fp["_OutlineLightingMix"].isNull()) dst.outlineLightingMix = std::clamp(fp["_OutlineLightingMix"].asFloat(0.85f), 0.0f, 1.0f);
        }
    }

    // Helper for reading typed glTF accessors
    auto accessorMeta = [&](int accIdx, const std::uint8_t*& ptr, std::size_t& count,
                            std::size_t& stride, int& compType, int& numComps) -> bool {
        if (accIdx < 0 || static_cast<std::size_t>(accIdx) >= accessors.size()) return false;
        const JsonVal& acc = accessors.at(static_cast<std::size_t>(accIdx));
        const int bvIdx = acc["bufferView"].asInt(-1);
        if (bvIdx < 0 || static_cast<std::size_t>(bvIdx) >= bufferViews.size()) return false;
        const JsonVal& bv = bufferViews.at(static_cast<std::size_t>(bvIdx));
        count = static_cast<std::size_t>(acc["count"].asInt(0));
        compType = acc["componentType"].asInt(5126);
        const std::string& t = acc["type"].asStr();
        numComps = (t == "SCALAR") ? 1 : (t == "VEC2") ? 2 : (t == "VEC3") ? 3 : (t == "VEC4") ? 4 : (t == "MAT4") ? 16 : 0;
        if (numComps == 0 || count == 0u) return false;
        const std::size_t compBytes = (compType == 5120 || compType == 5121) ? 1u :
                                      (compType == 5122 || compType == 5123) ? 2u : 4u;
        stride = static_cast<std::size_t>(bv["byteStride"].asInt(static_cast<int>(compBytes * static_cast<std::size_t>(numComps))));
        const std::size_t totalOff = static_cast<std::size_t>(bv["byteOffset"].asInt(0)) +
                                     static_cast<std::size_t>(acc["byteOffset"].asInt(0));
        if (totalOff + (count - 1u) * stride + compBytes * static_cast<std::size_t>(numComps) > binLen) return false;
        ptr = binPtr + totalOff;
        return true;
    };

    // 3. Parse Nodes & Hierarchy
    const JsonVal& gltfNodes = root["nodes"];
    nodes.clear();
    nodes.resize(gltfNodes.size());
    std::map<int, int> meshToSkin;
    for (std::size_t i = 0; i < gltfNodes.size(); ++i) {
        const JsonVal& gn = gltfNodes.at(i);
        VrmNode& nd = nodes[i];
        nd.name = gn["name"].asStr();
        if (gn["translation"].size() == 3u) {
            nd.restTranslation = {gn["translation"].at(0).asFloat(), gn["translation"].at(1).asFloat(), gn["translation"].at(2).asFloat()};
        }
        if (gn["rotation"].size() == 4u) {
            nd.restRotation = normalize(Quat{gn["rotation"].at(0).asFloat(), gn["rotation"].at(1).asFloat(),
                                             gn["rotation"].at(2).asFloat(), gn["rotation"].at(3).asFloat(1.0f)});
        }
        if (gn["scale"].size() == 3u) {
            nd.restScale = {gn["scale"].at(0).asFloat(1.0f), gn["scale"].at(1).asFloat(1.0f), gn["scale"].at(2).asFloat(1.0f)};
        }
        const JsonVal& ch = gn["children"];
        for (std::size_t c = 0; c < ch.size(); ++c) {
            const int ci = ch.at(c).asInt(-1);
            if (ci >= 0 && static_cast<std::size_t>(ci) < gltfNodes.size()) {
                nd.children.push_back(ci);
                nodes[static_cast<std::size_t>(ci)].parent = static_cast<int>(i);
            }
        }
        if (!gn["mesh"].isNull() && !gn["skin"].isNull()) {
            meshToSkin[gn["mesh"].asInt(-1)] = gn["skin"].asInt(-1);
        }
    }

    // 4. Parse Skins & InverseBindMatrices
    const JsonVal& gltfSkins = root["skins"];
    skins.clear();
    skins.resize(gltfSkins.size());
    for (std::size_t s = 0; s < gltfSkins.size(); ++s) {
        const JsonVal& gs = gltfSkins.at(s);
        const JsonVal& jArr = gs["joints"];
        skins[s].joints.reserve(jArr.size());
        for (std::size_t j = 0; j < jArr.size(); ++j) {
            skins[s].joints.push_back(jArr.at(j).asInt(0));
        }
        skins[s].inverseBindMatrices.assign(skins[s].joints.size(), Mat4::identity());
        const std::uint8_t* ptr = nullptr;
        std::size_t count = 0, stride = 0;
        int compType = 0, numComps = 0;
        if (accessorMeta(gs["inverseBindMatrices"].asInt(-1), ptr, count, stride, compType, numComps) &&
            compType == 5126 && numComps == 16) {
            const std::size_t n = std::min(count, skins[s].inverseBindMatrices.size());
            for (std::size_t k = 0; k < n; ++k) {
                std::memcpy(skins[s].inverseBindMatrices[k].elements.data(), ptr + k * stride, 64);
            }
        }
    }

    // 5. Parse Meshes, Merge Submeshes by Material, Parse Morph Targets & Bake Seam-Free Smooth Normals!
    const JsonVal& gltfMeshes = root["meshes"];
    meshes.clear();
    meshes.resize(gltfMeshes.size());
    for (std::size_t m = 0; m < gltfMeshes.size(); ++m) {
        const JsonVal& gm = gltfMeshes.at(m);
        const JsonVal& prims = gm["primitives"];
        if (prims.size() == 0u) continue;

        VrmSourceMesh& dstMesh = meshes[m];
        dstMesh.name = gm["name"].asStr();
        auto skIt = meshToSkin.find(static_cast<int>(m));
        dstMesh.skinIndex = (skIt != meshToSkin.end()) ? skIt->second : -1;

        // Read shared vertex buffer from primitive 0 (VRoid/UniVRM shares one vertex buffer per baked mesh)
        const JsonVal& p0 = prims.at(0);
        const JsonVal& attrs = p0["attributes"];
        const std::uint8_t *posPtr = nullptr, *nrmPtr = nullptr, *uvPtr = nullptr, *jntPtr = nullptr, *wgtPtr = nullptr;
        std::size_t posCnt = 0, posStr = 0, nrmCnt = 0, nrmStr = 0, uvCnt = 0, uvStr = 0, jntCnt = 0, jntStr = 0, wgtCnt = 0, wgtStr = 0;
        int posCT = 0, posNC = 0, nrmCT = 0, nrmNC = 0, uvCT = 0, uvNC = 0, jntCT = 0, jntNC = 0, wgtCT = 0, wgtNC = 0;
        if (!accessorMeta(attrs["POSITION"].asInt(-1), posPtr, posCnt, posStr, posCT, posNC)) continue;
        accessorMeta(attrs["NORMAL"].asInt(-1), nrmPtr, nrmCnt, nrmStr, nrmCT, nrmNC);
        accessorMeta(attrs["TEXCOORD_0"].asInt(-1), uvPtr, uvCnt, uvStr, uvCT, uvNC);
        accessorMeta(attrs["JOINTS_0"].asInt(-1), jntPtr, jntCnt, jntStr, jntCT, jntNC);
        accessorMeta(attrs["WEIGHTS_0"].asInt(-1), wgtPtr, wgtCnt, wgtStr, wgtCT, wgtNC);

        dstMesh.restVertices.resize(posCnt);
        for (std::size_t v = 0; v < posCnt; ++v) {
            Vertex& vert = dstMesh.restVertices[v];
            std::memcpy(vert.position, posPtr + v * posStr, 12);
            if (nrmPtr != nullptr && v < nrmCnt) std::memcpy(vert.normal, nrmPtr + v * nrmStr, 12);
            else { vert.normal[0] = 0.0f; vert.normal[1] = 1.0f; vert.normal[2] = 0.0f; }
            if (uvPtr != nullptr && v < uvCnt) std::memcpy(vert.uv, uvPtr + v * uvStr, 8);
            if (jntPtr != nullptr && v < jntCnt) {
                if (jntCT == 5123) { // UNSIGNED_SHORT
                    std::uint16_t j16[4]{};
                    std::memcpy(j16, jntPtr + v * jntStr, 8);
                    for (int c = 0; c < 4; ++c) vert.joints[c] = j16[c];
                } else if (jntCT == 5121) { // UNSIGNED_BYTE
                    std::uint8_t j8[4]{};
                    std::memcpy(j8, jntPtr + v * jntStr, 4);
                    for (int c = 0; c < 4; ++c) vert.joints[c] = j8[c];
                }
            }
            if (wgtPtr != nullptr && v < wgtCnt && wgtCT == 5126) {
                std::memcpy(vert.weights, wgtPtr + v * wgtStr, 16);
                const float wSum = vert.weights[0] + vert.weights[1] + vert.weights[2] + vert.weights[3];
                if (wSum > 1.0e-5f) {
                    for (int c = 0; c < 4; ++c) vert.weights[c] /= wSum;
                }
            }
        }

        // Morph targets (Face expressions!)
        const JsonVal& targets = p0["targets"];
        dstMesh.morphTargets.resize(targets.size());
        for (std::size_t t = 0; t < targets.size(); ++t) {
            const JsonVal& tg = targets.at(t);
            const std::uint8_t *tpPtr = nullptr, *tnPtr = nullptr;
            std::size_t tpCnt = 0, tpStr = 0, tnCnt = 0, tnStr = 0;
            int tpCT = 0, tpNC = 0, tnCT = 0, tnNC = 0;
            if (accessorMeta(tg["POSITION"].asInt(-1), tpPtr, tpCnt, tpStr, tpCT, tpNC) && tpCT == 5126 && tpNC == 3) {
                dstMesh.morphTargets[t].positionDeltas.resize(tpCnt);
                for (std::size_t v = 0; v < tpCnt; ++v) {
                    std::memcpy(&dstMesh.morphTargets[t].positionDeltas[v], tpPtr + v * tpStr, 12);
                }
            }
            if (accessorMeta(tg["NORMAL"].asInt(-1), tnPtr, tnCnt, tnStr, tnCT, tnNC) && tnCT == 5126 && tnNC == 3) {
                dstMesh.morphTargets[t].normalDeltas.resize(tnCnt);
                for (std::size_t v = 0; v < tnCnt; ++v) {
                    std::memcpy(&dstMesh.morphTargets[t].normalDeltas[v], tnPtr + v * tnStr, 12);
                }
            }
        }

        // Merge primitive index buffers sharing the same material (reduces 60 Hair primitives -> 4!)
        std::map<std::size_t, std::vector<std::uint32_t>> matMergedIndices;
        std::vector<std::uint32_t> allMeshIndices;
        const VrmTextureRGBA* faceOutlineMaskTex = nullptr;
        for (std::size_t p = 0; p < prims.size(); ++p) {
            const JsonVal& pr = prims.at(p);
            const std::size_t matIdx = static_cast<std::size_t>(std::max(0, pr["material"].asInt(0)));
            if (matIdx < materials.size() && materials[matIdx].outlineWidthTexIndex >= 0) {
                const int oIdx = materials[matIdx].outlineWidthTexIndex;
                if (static_cast<std::size_t>(oIdx) < textures.size()) {
                    faceOutlineMaskTex = &textures[static_cast<std::size_t>(oIdx)];
                }
            }
            const std::uint8_t* iPtr = nullptr;
            std::size_t iCnt = 0, iStr = 0;
            int iCT = 0, iNC = 0;
            if (!accessorMeta(pr["indices"].asInt(-1), iPtr, iCnt, iStr, iCT, iNC)) continue;
            auto& bucket = matMergedIndices[matIdx];
            bucket.reserve(bucket.size() + iCnt);
            for (std::size_t k = 0; k < iCnt; ++k) {
                std::uint32_t idx = 0u;
                if (iCT == 5125) std::memcpy(&idx, iPtr + k * iStr, 4);
                else if (iCT == 5123) { std::uint16_t v16 = 0; std::memcpy(&v16, iPtr + k * iStr, 2); idx = v16; }
                else if (iCT == 5121) { idx = *(iPtr + k * iStr); }
                bucket.push_back(idx);
                allMeshIndices.push_back(idx);
            }
        }

        for (auto& [matIdx, idxs] : matMergedIndices) {
            VrmSourceMesh::SubmeshPrimitive sub;
            sub.vrmMaterialIndex = matIdx;
            sub.indices = std::move(idxs);
            dstMesh.submeshes.push_back(std::move(sub));
        }

        // Feature #5: Bake seam-free smooth normals & vertex outline masks across the unified mesh!
        bakeSmoothOutlineNormalsAndMasks(dstMesh.restVertices, allMeshIndices,
                                         dstMesh.bakedSmoothNormals, dstMesh.vertexOutlineMasks,
                                         faceOutlineMaskTex);
    }

    // 6. Parse Humanoid Bone Mapping, BlendShape Bindings & SecondaryAnimation SpringBone Chains
    humanoidNodeMap.clear();
    morphBindings.clear();
    springChains.clear();

    if (!extVrm0.isNull()) {
        const JsonVal& hBones = extVrm0["humanoid"]["humanBones"];
        for (std::size_t i = 0; i < hBones.size(); ++i) {
            const std::string& bName = hBones.at(i)["bone"].asStr();
            const int nodeIdx = hBones.at(i)["node"].asInt(-1);
            if (!bName.empty() && nodeIdx >= 0) {
                humanoidNodeMap[bName] = nodeIdx;
            }
        }

        const JsonVal& groups = extVrm0["blendShapeMaster"]["blendShapeGroups"];
        for (std::size_t g = 0; g < groups.size(); ++g) {
            const JsonVal& gr = groups.at(g);
            ExpressionPreset preset = ExpressionPreset::Neutral;
            if (!mapPresetString(gr["presetName"].asStr(), preset) &&
                !mapPresetString(gr["name"].asStr(), preset)) {
                continue;
            }
            const JsonVal& binds = gr["binds"];
            for (std::size_t b = 0; b < binds.size(); ++b) {
                VrmExpressionMorphBinding mb;
                mb.preset = preset;
                mb.meshIndex = binds.at(b)["mesh"].asInt(0);
                mb.targetIndex = binds.at(b)["index"].asInt(0);
                mb.weightScale = binds.at(b)["weight"].asFloat(100.0f) * 0.01f;
                morphBindings.push_back(mb);
            }
        }

        // VRM 0.0 secondaryAnimation.boneGroups (hair, ponytail, skirt, sleeves)
        const JsonVal& boneGroups = extVrm0["secondaryAnimation"]["boneGroups"];
        auto collectChainRecursive = [&](auto& self, int nodeIdx, float stiff, float drag, float grav, float rad) -> void {
            if (nodeIdx < 0 || static_cast<std::size_t>(nodeIdx) >= nodes.size()) return;
            const VrmNode& nd = nodes[static_cast<std::size_t>(nodeIdx)];
            VrmSpringBoneChain sc;
            sc.nodeIndex = nodeIdx;
            sc.stiffness = std::clamp(stiff, 0.15f, 1.0f);
            sc.dragForce = std::clamp(drag, 0.05f, 0.85f);
            sc.gravityPower = std::clamp(grav, 0.0f, 0.5f);
            sc.hitRadius = std::clamp(rad, 0.01f, 0.12f);
            if (!nd.children.empty()) {
                const Vec3 childTrs = nodes[static_cast<std::size_t>(nd.children[0])].restTranslation;
                const float len = length(childTrs);
                sc.boneLength = std::max(len, 0.06f);
                sc.localChildDir = (len > 1.0e-4f) ? (childTrs * (1.0f / len)) : Vec3{0.0f, -1.0f, 0.0f};
            } else {
                sc.boneLength = 0.08f;
                sc.localChildDir = {0.0f, -1.0f, 0.0f};
            }
            springChains.push_back(sc);
            for (int ch : nd.children) {
                self(self, ch, stiff, drag, grav, rad);
            }
        };

        for (std::size_t bg = 0; bg < boneGroups.size(); ++bg) {
            const JsonVal& g = boneGroups.at(bg);
            const std::string comment = toLowerAscii(g["comment"].asStr());
            if (comment == "bust") continue; // Keep upper torso stable; animate hair/ponytail/skirt/sleeves!
            const float stiff = g["stiffiness"].asFloat(0.55f);
            const float drag = g["dragForce"].asFloat(0.28f);
            const float grav = g["gravityPower"].asFloat(0.08f);
            const float rad = g["hitRadius"].asFloat(0.025f);
            const JsonVal& rootBones = g["bones"];
            for (std::size_t r = 0; r < rootBones.size(); ++r) {
                collectChainRecursive(collectChainRecursive, rootBones.at(r).asInt(-1), stiff, drag, grav, rad);
            }
        }
    }

    loaded = !meshes.empty() && !materials.empty();
    return loaded;
}

int VrmCharacterAsset::findHumanoidNode(const std::string& vrmBoneName) const noexcept {
    auto it = humanoidNodeMap.find(vrmBoneName);
    return (it != humanoidNodeMap.end()) ? it->second : -1;
}

Vec3 VrmCharacterAsset::getNodeWorldPosition(int nodeIdx, const Mat4& characterRootWorld) const noexcept {
    if (nodeIdx < 0 || static_cast<std::size_t>(nodeIdx) >= nodes.size()) return {0.0f, 1.54f, 0.0f};
    const Mat4 m = characterRootWorld * nodes[static_cast<std::size_t>(nodeIdx)].worldMatrix;
    return {m(0, 3), m(1, 3), m(2, 3)};
}

void VrmCharacterAsset::updateAndSkinToScene(DemoScene& scene,
                                             const Mat4& characterRootWorld,
                                             const ExpressionComponent& expressions,
                                             const HumanoidComponent& humanoid,
                                             const WeatherWind& wind,
                                             float dtSeconds,
                                             float elapsedSeconds,
                                             Vec3 cameraWorldPos,
                                             bool swordSlashActionPose,
                                             float actionSlashPhase) {
    if (!loaded) return;

    // 1. Reset all nodes to rest TRS
    for (VrmNode& nd : nodes) {
        nd.animTranslation = nd.restTranslation;
        nd.animRotation = nd.restRotation;
        nd.animScale = nd.restScale;
        nd.extraBoneModifier = Mat4::identity();
    }

    auto rotateBoneEuler = [&](const char* boneName, Vec3 eulerXyz) {
        const int idx = findHumanoidNode(boneName);
        if (idx >= 0 && static_cast<std::size_t>(idx) < nodes.size()) {
            nodes[static_cast<std::size_t>(idx)].animRotation =
                normalize(nodes[static_cast<std::size_t>(idx)].animRotation * quatFromEulerXYZ(eulerXyz));
        }
    };

    // 2. Apply Charismatic Anime Shrine-Swordmistress Pose (Note VRM 0.0 local frame: +X is char left, -X is char right, -Z is char forward!)
    // Let's verify: in Victoria_Rubin.vrm rest T-pose:
    //   leftUpperArm translation = (-0.086, -0.015, -0.005) -> extends along -X!
    //   rightUpperArm translation = (+0.086, -0.015, -0.005) -> extends along +X!
    //   EyeIris Z = -0.077 -> forward is -Z!
    // Therefore:
    //   Lowering leftUpperArm (-X -> -Y): rotate around +Z by +1.14 rad (~65 deg)!
    //   Lowering rightUpperArm (+X -> -Y): rotate around +Z by -1.04 rad (~-60 deg)!
    //   Bending forearm forward (-Z):
    //     For leftLowerArm (-X): rotating around -Y moves -X toward -Z!
    //     For rightLowerArm (+X): rotating around +Y moves +X toward -Z!
    const float breath = std::sin(elapsedSeconds * 2.1f);
    if (const int hipsIdx = findHumanoidNode("hips"); hipsIdx >= 0) {
        nodes[static_cast<std::size_t>(hipsIdx)].animTranslation.y += 0.008f * breath;
    }
    rotateBoneEuler("spine", {0.025f * breath, -0.06f, 0.015f});
    rotateBoneEuler("chest", {-0.03f, -0.05f, 0.0f});

    // Humanoid LookAt (remember character faces -Z in model space; root rotates 180 deg around Y to face +Z!)
    const Quat hd = humanoid.headDeltaRotation;
    const Quat localLook{-hd.x, hd.y, -hd.z, hd.w};
    if (const int neckIdx = findHumanoidNode("neck"); neckIdx >= 0) {
        nodes[static_cast<std::size_t>(neckIdx)].animRotation =
            normalize(nodes[static_cast<std::size_t>(neckIdx)].animRotation * slerp(Quat::identity(), localLook, 0.35f));
    }
    if (const int headIdx = findHumanoidNode("head"); headIdx >= 0) {
        nodes[static_cast<std::size_t>(headIdx)].animRotation =
            normalize(nodes[static_cast<std::size_t>(headIdx)].animRotation * slerp(Quat::identity(), localLook, 0.65f));
    }

    // Left arm: graceful anime idle poise beside skirt hip
    rotateBoneEuler("leftShoulder", {0.0f, 0.0f, 0.08f});
    rotateBoneEuler("leftUpperArm", {0.08f, -0.14f, 1.16f + 0.03f * breath});
    rotateBoneEuler("leftLowerArm", {0.10f, -0.42f, 0.14f});
    rotateBoneEuler("leftHand", {0.0f, -0.15f, -0.18f});

    // Right arm: wielding the luminous Sakura Spirit Katana!
    if (swordSlashActionPose) {
        const float swing = std::sin(actionSlashPhase);
        rotateBoneEuler("rightShoulder", {0.0f, 0.12f, -0.06f});
        rotateBoneEuler("rightUpperArm", {-0.38f - 0.22f * swing, 0.52f + 0.38f * swing, -0.62f});
        rotateBoneEuler("rightLowerArm", {-0.18f, 0.68f + 0.25f * swing, -0.12f});
        rotateBoneEuler("rightHand", {0.15f, 0.22f, 0.10f});
    } else {
        const float sway = 0.06f * std::sin(elapsedSeconds * 1.8f);
        rotateBoneEuler("rightShoulder", {0.0f, 0.05f, -0.06f});
        rotateBoneEuler("rightUpperArm", {-0.18f, 0.28f + sway, -1.02f});
        rotateBoneEuler("rightLowerArm", {-0.16f, 0.62f + sway * 0.8f, -0.14f});
        rotateBoneEuler("rightHand", {0.12f, 0.15f, 0.08f});
    }

    // Subtle natural A-stance on legs so silhouette reads dynamically
    rotateBoneEuler("leftUpperLeg", {0.02f, 0.03f, -0.035f});
    rotateBoneEuler("rightUpperLeg", {-0.02f, -0.04f, 0.042f});
    rotateBoneEuler("leftLowerLeg", {-0.04f, 0.0f, 0.0f});
    rotateBoneEuler("rightLowerLeg", {-0.05f, 0.0f, 0.0f});

    // Softly curled anime fingers on left hand + tight katana grip fist on right hand!
    for (const char* f : {"leftIndexProximal", "leftMiddleProximal", "leftRingProximal", "leftLittleProximal"}) {
        rotateBoneEuler(f, {0.0f, 0.0f, 0.32f});
    }
    for (const char* f : {"rightIndexProximal", "rightMiddleProximal", "rightRingProximal", "rightLittleProximal"}) {
        rotateBoneEuler(f, {0.0f, 0.0f, -1.28f});
    }
    for (const char* f : {"rightIndexIntermediate", "rightMiddleIntermediate", "rightRingIntermediate", "rightLittleIntermediate"}) {
        rotateBoneEuler(f, {0.0f, 0.0f, -1.35f});
    }
    for (const char* f : {"rightIndexDistal", "rightMiddleDistal", "rightRingDistal", "rightLittleDistal"}) {
        rotateBoneEuler(f, {0.0f, 0.0f, -1.10f});
    }
    rotateBoneEuler("rightThumbProximal", {0.25f, -0.55f, -0.45f});
    rotateBoneEuler("rightThumbIntermediate", {0.15f, -0.45f, -0.55f});

    // 3. Forward Kinematics Pass 1 (before SpringBones & ArcSys Modifiers)
    auto evalHierarchy = [&](auto& self, int idx, const Mat4& parentWorld) -> void {
        VrmNode& nd = nodes[static_cast<std::size_t>(idx)];
        nd.localMatrix = translation(nd.animTranslation) * quatToMat4(nd.animRotation) * scaling(nd.animScale);
        nd.worldMatrix = nd.extraBoneModifier * (parentWorld * nd.localMatrix);
        for (int ch : nd.children) {
            self(self, ch, nd.worldMatrix);
        }
    };
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].parent == -1) {
            evalHierarchy(evalHierarchy, static_cast<int>(i), Mat4::identity());
        }
    }

    // 4. Verlet VRM SecondaryAnimation SpringBone Pass (Hair bangs, side-ponytail, skirt, sleeves)
    const float dt = std::clamp(dtSeconds, 1.0f / 240.0f, 1.0f / 20.0f);
    const Mat4 invCharRoot = inverse(characterRootWorld);
    (void)invCharRoot;
    const Vec3 windDirNorm = normalize(wind.direction);
    for (std::size_t s = 0; s < springChains.size(); ++s) {
        VrmSpringBoneChain& sc = springChains[s];
        if (sc.nodeIndex < 0 || static_cast<std::size_t>(sc.nodeIndex) >= nodes.size()) continue;
        VrmNode& nd = nodes[static_cast<std::size_t>(sc.nodeIndex)];
        const Mat4 parentW = (nd.parent >= 0) ? (characterRootWorld * nodes[static_cast<std::size_t>(nd.parent)].worldMatrix)
                                              : characterRootWorld;
        const Mat4 restWorld = parentW * (translation(nd.restTranslation) * quatToMat4(nd.restRotation) * scaling(nd.restScale));
        const Vec3 headPos{restWorld(0, 3), restWorld(1, 3), restWorld(2, 3)};
        const Vec4 restTip4 = restWorld * Vec4{sc.localChildDir.x * sc.boneLength,
                                               sc.localChildDir.y * sc.boneLength,
                                               sc.localChildDir.z * sc.boneLength, 1.0f};
        const Vec3 restTail{restTip4.x, restTip4.y, restTip4.z};

        if (!sc.initialized || dtSeconds <= 0.0f) {
            sc.currentTailWorld = restTail;
            sc.prevTailWorld = restTail;
            sc.initialized = true;
            continue;
        }

        const Vec3 inertia = (sc.currentTailWorld - sc.prevTailWorld) * (1.0f - sc.dragForce);
        const float wave = std::sin(elapsedSeconds * 3.4f + static_cast<float>(s) * 0.55f + headPos.y * 2.5f);
        const Vec3 windPush = windDirNorm * (wind.speed * 0.0038f * (0.65f + 0.35f * wave)) * dt;
        const Vec3 gravityPush{0.0f, -sc.gravityPower * 0.012f * dt, 0.0f};
        const Vec3 stiffnessPull = (restTail - sc.currentTailWorld) * (sc.stiffness * 0.28f);

        Vec3 nextTail = sc.currentTailWorld + inertia + stiffnessPull + windPush + gravityPush;

        // Couple Verlet SpringBone tails against live Jolt Physics v5 world-space colliders!
        for (const VrmWorldColliderSphere& col : externalWorldColliders) {
            const Vec3 delta = nextTail - col.center;
            const float minDist = col.radius + sc.hitRadius;
            const float distSq = dot(delta, delta);
            if (distSq < minDist * minDist) {
                const Vec3 pushDir = (distSq > 1.0e-8f) ? normalize(delta) : Vec3{0.0f, 1.0f, 0.0f};
                nextTail = col.center + pushDir * minDist;
            }
        }

        const Vec3 dir = normalize(nextTail - headPos);
        nextTail = headPos + dir * sc.boneLength;

        sc.prevTailWorld = sc.currentTailWorld;
        sc.currentTailWorld = nextTail;

        // Compute world delta rotation from restDir to currentDir, mapped into local joint rotation
        const Vec3 restDirW = normalize(restTail - headPos);
        const float cosA = std::clamp(dot(restDirW, dir), -1.0f, 1.0f);
        if (cosA < 0.9998f) {
            Vec3 axisW = cross(restDirW, dir);
            if (dot(axisW, axisW) > 1.0e-8f) {
                axisW = normalize(axisW);
                const float angle = std::min(std::acos(cosA), 0.42f); // Clamp max spring twist to avoid self-intersection
                // Transform world axis into restWorld local basis
                const Vec3 rx{restWorld(0, 0), restWorld(1, 0), restWorld(2, 0)};
                const Vec3 ry{restWorld(0, 1), restWorld(1, 1), restWorld(2, 1)};
                const Vec3 rz{restWorld(0, 2), restWorld(1, 2), restWorld(2, 2)};
                const Vec3 localAxis = normalize(Vec3{dot(axisW, rx), dot(axisW, ry), dot(axisW, rz)});
                nd.animRotation = normalize(nd.restRotation * quatFromAxisAngle(localAxis, angle));
            }
        }
    }

    // Re-evaluate hierarchy after spring rotations
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].parent == -1) {
            evalHierarchy(evalHierarchy, static_cast<int>(i), Mat4::identity());
        }
    }

    // 5. Feature #6: Guilty Gear / ArcSys Camera-Axis Perspective-Foreshortening Bone Modifier!
    if (arcSysModifier.enablePerspectiveForeshortening) {
        // Transform camera into character-local coordinates so foreshortening composes directly in model space
        const Mat4 invRoot = inverse(characterRootWorld);
        const Vec4 camLocal4 = invRoot * Vec4{cameraWorldPos.x, cameraWorldPos.y, cameraWorldPos.z, 1.0f};
        const Vec3 camLocal{camLocal4.x, camLocal4.y, camLocal4.z};

        for (const char* limbBone : {"rightLowerArm", "rightHand"}) {
            const int bIdx = findHumanoidNode(limbBone);
            if (bIdx >= 0 && static_cast<std::size_t>(bIdx) < nodes.size()) {
                const Mat4& wm = nodes[static_cast<std::size_t>(bIdx)].worldMatrix;
                const Vec3 bonePos{wm(0, 3), wm(1, 3), wm(2, 3)};
                const float s = ( std::strcmp(limbBone, "rightHand") == 0 )
                    ? arcSysModifier.foregroundLimbScale
                    : lerp(1.0f, arcSysModifier.foregroundLimbScale, 0.55f);
                const float p = ( std::strcmp(limbBone, "rightHand") == 0 )
                    ? arcSysModifier.perpendicularExpand
                    : lerp(1.0f, arcSysModifier.perpendicularExpand, 0.55f);
                const Mat4 fs = ArcSysBoneSmearModifier::computeCameraForeshorteningMatrix(bonePos, camLocal, s, p);
                auto applySubtree = [&](auto& self, int idx) -> void {
                    nodes[static_cast<std::size_t>(idx)].worldMatrix = fs * nodes[static_cast<std::size_t>(idx)].worldMatrix;
                    for (int ch : nodes[static_cast<std::size_t>(idx)].children) self(self, ch);
                };
                applySubtree(applySubtree, bIdx);
            }
        }
    }

    // 6. Precompute Skinning Palette per Skin
    std::vector<std::vector<Mat4>> skinPalettes(skins.size());
    for (std::size_t s = 0; s < skins.size(); ++s) {
        const std::size_t nj = skins[s].joints.size();
        skinPalettes[s].resize(nj, Mat4::identity());
        for (std::size_t j = 0; j < nj; ++j) {
            const int nodeIdx = skins[s].joints[j];
            if (nodeIdx >= 0 && static_cast<std::size_t>(nodeIdx) < nodes.size()) {
                skinPalettes[s][j] = nodes[static_cast<std::size_t>(nodeIdx)].worldMatrix * skins[s].inverseBindMatrices[j];
            }
        }
    }

    // 7. Apply VRM Facial Morph Targets + LBS Skinning + Feature #6 Motion-Vector Smear-Frame Extrusion!
    std::vector<Vertex> morphed;
    std::vector<Vertex> skinned;
    std::vector<Vec3> skinnedSmoothNrm;

    for (std::size_t m = 0; m < meshes.size(); ++m) {
        VrmSourceMesh& src = meshes[m];
        const std::size_t nv = src.restVertices.size();
        if (nv == 0u || src.submeshes.empty()) continue;

        morphed = src.restVertices;
        if (!src.morphTargets.empty()) {
            for (const VrmExpressionMorphBinding& mb : morphBindings) {
                if (static_cast<std::size_t>(mb.meshIndex) != m) continue;
                const float w = expressions.getPresetWeight(mb.preset) * mb.weightScale;
                if (w <= 1.0e-3f || static_cast<std::size_t>(mb.targetIndex) >= src.morphTargets.size()) continue;
                const VrmMorphTargetDelta& delta = src.morphTargets[static_cast<std::size_t>(mb.targetIndex)];
                const std::size_t dCount = std::min(nv, delta.positionDeltas.size());
                for (std::size_t v = 0; v < dCount; ++v) {
                    morphed[v].position[0] += delta.positionDeltas[v].x * w;
                    morphed[v].position[1] += delta.positionDeltas[v].y * w;
                    morphed[v].position[2] += delta.positionDeltas[v].z * w;
                }
            }
        }

        skinned.resize(nv);
        skinnedSmoothNrm.resize(nv);
        const bool hasSkin = (src.skinIndex >= 0 && static_cast<std::size_t>(src.skinIndex) < skinPalettes.size());
        const auto* palette = hasSkin ? &skinPalettes[static_cast<std::size_t>(src.skinIndex)] : nullptr;

        if (!src.hasPrevPositions || src.prevSkinnedPositions.size() != nv) {
            src.prevSkinnedPositions.assign(nv, Vec3{0.0f, 0.0f, 0.0f});
        }

        for (std::size_t v = 0; v < nv; ++v) {
            const Vertex& inV = morphed[v];
            Vertex outV = inV;
            const Vec3 inPos{inV.position[0], inV.position[1], inV.position[2]};
            const Vec3 inNrm{inV.normal[0], inV.normal[1], inV.normal[2]};
            const Vec3 inSmNrm = (v < src.bakedSmoothNormals.size()) ? src.bakedSmoothNormals[v] : inNrm;

            Vec3 skPos = inPos;
            Vec3 skNrm = inNrm;
            Vec3 skSmNrm = inSmNrm;

            if (palette != nullptr && !palette->empty()) {
                Mat4 skinM{};
                skinM.elements.fill(0.0f);
                for (int c = 0; c < 4; ++c) {
                    const float w = inV.weights[c];
                    if (w <= 1.0e-6f) continue;
                    const std::uint32_t j = std::min<std::uint32_t>(inV.joints[c], static_cast<std::uint32_t>(palette->size() - 1u));
                    const Mat4& jm = (*palette)[j];
                    for (std::size_t e = 0; e < 16u; ++e) {
                        skinM.elements[e] += jm.elements[e] * w;
                    }
                }
                const Vec4 p4 = skinM * Vec4{inPos.x, inPos.y, inPos.z, 1.0f};
                skPos = {p4.x, p4.y, p4.z};
                const Vec4 n4 = skinM * Vec4{inNrm.x, inNrm.y, inNrm.z, 0.0f};
                skNrm = normalize(Vec3{n4.x, n4.y, n4.z});
                const Vec4 sn4 = skinM * Vec4{inSmNrm.x, inSmNrm.y, inSmNrm.z, 0.0f};
                skSmNrm = normalize(Vec3{sn4.x, sn4.y, sn4.z});
            }

            // Feature #6: Motion-Vector Smear-Frame Vertex Extrusion on rapid limb/hair swings!
            const Vec3 rawPos = skPos;
            if (arcSysModifier.enableMotionSmearFrames && src.hasPrevPositions && dtSeconds > 1.0e-4f) {
                const Vec3 vel = (rawPos - src.prevSkinnedPositions[v]);
                const float speed = length(vel);
                if (speed > 0.008f) {
                    const Vec3 trailDir = -(vel * (1.0f / speed));
                    const float trailingAlignment = dot(skNrm, trailDir);
                    if (trailingAlignment > 0.12f) {
                        const float streakHash = 0.55f + 0.45f * std::sin(static_cast<float>(v) * 12.9898f);
                        const float stretch = std::min(speed * arcSysModifier.smearVelocityScale * trailingAlignment * streakHash,
                                                       arcSysModifier.smearMaxStretchMeters);
                        skPos += trailDir * stretch;
                    }
                }
            }
            src.prevSkinnedPositions[v] = rawPos;

            outV.position[0] = skPos.x;
            outV.position[1] = skPos.y;
            outV.position[2] = skPos.z;
            outV.normal[0] = skNrm.x;
            outV.normal[1] = skNrm.y;
            outV.normal[2] = skNrm.z;
            // Pack baked outline masks into vertex.color RGB (`R` = widthMask, `G` = zBias, `B` = shadowBias)
            if (v < src.vertexOutlineMasks.size()) {
                outV.color[0] = src.vertexOutlineMasks[v].x;
                outV.color[1] = src.vertexOutlineMasks[v].y;
                outV.color[2] = src.vertexOutlineMasks[v].z;
                outV.color[3] = 1.0f;
            }
            skinned[v] = outV;
            skinnedSmoothNrm[v] = skSmNrm;
        }
        src.hasPrevPositions = true;

        // Scatter shared skinned vertex buffer into each submesh slot in DemoScene
        for (const auto& sub : src.submeshes) {
            if (sub.sceneMeshSlot < scene.meshes.size()) {
                MeshData& dst = scene.meshes[sub.sceneMeshSlot];
                dst.vertices = skinned;
                dst.smoothNormals = skinnedSmoothNrm;
                dst.outlineMasks = src.vertexOutlineMasks;
            }
        }
    }
}

} // namespace sakura::anime
