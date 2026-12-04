#include "sakura/engine/RmlUiSystem.hpp"

#include <RmlUi/Core.h>
#include <RmlUi/Core/CallbackTexture.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/FontEngineInterface.h>
#include <RmlUi/Core/RenderInterface.h>
#include <RmlUi/Core/RenderManager.h>
#include <RmlUi/Core/SystemInterface.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "stb_image.h" // header-only use: the single implementation lives in VrmCharacterAsset.cpp
#include <mutex>
#include <unordered_map>
#include <vector>

namespace sakura {

namespace {

// Self-contained embedded Roboto-Regular TrueType font bytes from Walnut
#include "../../third_party/walnut/Walnut/ImGui/Roboto-Regular.embed"

std::uint32_t decodeUtf8Next(const char*& p, const char* end) noexcept {
    if (p >= end) return 0u;
    const auto c0 = static_cast<unsigned char>(*p++);
    if (c0 < 0x80u) return c0;
    if ((c0 & 0xE0u) == 0xC0u && p < end) {
        const auto c1 = static_cast<unsigned char>(*p++);
        return ((c0 & 0x1Fu) << 6u) | (c1 & 0x3Fu);
    }
    if ((c0 & 0xF0u) == 0xE0u && p + 1 < end) {
        const auto c1 = static_cast<unsigned char>(*p++);
        const auto c2 = static_cast<unsigned char>(*p++);
        return ((c0 & 0x0Fu) << 12u) | ((c1 & 0x3Fu) << 6u) | (c2 & 0x3Fu);
    }
    if ((c0 & 0xF8u) == 0xF0u && p + 2 < end) {
        const auto c1 = static_cast<unsigned char>(*p++);
        const auto c2 = static_cast<unsigned char>(*p++);
        const auto c3 = static_cast<unsigned char>(*p++);
        return ((c0 & 0x07u) << 18u) | ((c1 & 0x3Fu) << 12u) | ((c2 & 0x3Fu) << 6u) | (c3 & 0x3Fu);
    }
    return '?';
}

// ============================================================================
// 1. Custom Rml::SystemInterface
// ============================================================================
class SakuraRmlSystemInterface final : public Rml::SystemInterface {
public:
    double elapsed{0.0};
    double GetElapsedTime() override { return elapsed; }
    bool LogMessage(Rml::Log::Type /*type*/, const Rml::String& /*message*/) override { return true; }
};

// ============================================================================
// 2. Custom stb_truetype Rml::FontEngineInterface (Zero FreeType Dependency!)
// ============================================================================
class StbTrueTypeFontEngine final : public Rml::FontEngineInterface {
public:
    static constexpr std::uint32_t kPhosphorIcons[] = {
        0xE5BAu, 0xE40Au, 0xE40Eu, 0xE270u, 0xE272u, 0xE432u, 0xE434u, 0xE16Cu,
        0xE166u, 0xE6A2u, 0xE46Au, 0xE6A4u, 0xE2A8u, 0xE624u, 0xE2DEu, 0xE5AAu,
        0xE472u, 0xE330u, 0xE3D0u, 0xE39Eu, 0xE3DAu, 0xE42Au, 0xE182u, 0xE184u,
        0xE4F6u, 0xE4F8u, 0xE06Cu, 0xE058u, 0xE13Au, 0xE136u, 0xE0E6u, 0xEB7Au,
        0xE922u, 0xE68Eu, 0xE4C4u, 0xE614u, 0xE67Eu, 0xE44Au, 0xE340u, 0xE220u,
        0xE610u, 0xE628u, 0xE278u, 0xE6ECu, 0xE408u, 0xE914u, 0xE1C8u, 0xE1DAu,
        0xE6B6u, 0xE7FCu, 0xE2FEu, 0xE6CCu, 0xE1ECu, 0xE2CEu, 0xE3E8u,
    };
    static constexpr int kPhosphorCount = static_cast<int>(sizeof(kPhosphorIcons) / sizeof(kPhosphorIcons[0]));

    struct IconGlyphMetric {
        float xoff{0.0f}, yoff{0.0f}, xadvance{16.0f};
        float u0{0.0f}, v0{0.0f}, u1{0.0f}, v1{0.0f};
        float w{0.0f}, h{0.0f};
        bool valid{false};
    };

    struct BakedSizeFace {
        int pixelSize{16};
        // RmlUi's style system asks for a face per (family, style, weight). Only the
        // embedded Roboto Regular exists, so bold faces are synthesised by stamping the
        // glyph quads extra times one pixel right/down. It is not a real Bold cut, but it
        // gives display headers the visual weight the art direction needs.
        bool syntheticBold{false};
        Rml::FontMetrics metrics{};
        static constexpr int kAtlasW = 1024;
        static constexpr int kAtlasH = 1024;
        static constexpr int kAsciiH = 256;      // rows   0..255 : ASCII 32..127
        static constexpr int kIconBandY = 256;   // rows 256..511 : Phosphor 64px icons
        static constexpr int kCjkBandY = 512;    // rows 512..1023: lazily packed CJK
        static constexpr int kFirstChar = 32;
        static constexpr int kCharCount = 96; // ASCII 32..127
        stbtt_bakedchar cdata[kCharCount]{};
        std::unordered_map<std::uint32_t, IconGlyphMetric> phosphorGlyphs;
        // Lazily packed Unicode glyphs (Hiragana / Katakana / Han / Hangul) plus a
        // simple shelf allocator that grows the atlas as new codepoints appear.
        std::unordered_map<std::uint32_t, IconGlyphMetric> unicodeGlyphs;
        int cjkPenX{0};
        int cjkPenY{kCjkBandY};
        int cjkRowHeight{0};
        bool cjkAtlasFull{false};
        std::vector<Rml::byte> rgbaPremul; // 1024x1024x4 premultiplied white+alpha
        Rml::CallbackTextureSource texSource;
    };

    stbtt_fontinfo fontInfo{};
    bool fontReady{false};
    std::vector<std::uint8_t> customFontData;

    // Display face (Anton, SIL OFL 1.1). Used whenever RmlUi asks for a bold face, which is
    // how the art-direction sheet selects headers/CTAs. Real Bold cut, not synthetic.
    stbtt_fontinfo displayInfo{};
    bool displayReady{false};
    std::vector<std::uint8_t> displayFontData;

    stbtt_fontinfo phosphorInfo{};
    bool phosphorReady{false};
    std::vector<std::uint8_t> phosphorFontData;

    // Unicode fallback faces (Noto Sans JP / SC / KR subsets, SIL OFL 1.1).
    static constexpr int kCjkFaceCount = 3;
    struct UnicodeFace {
        stbtt_fontinfo info{};
        bool ready{false};
        std::vector<std::uint8_t> data;
    };
    UnicodeFace cjkFaces[kCjkFaceCount];
    // Which CJK face wins for shared Han codepoints. Han shapes differ between
    // Japanese, Simplified Chinese and Korean hanja, so the active UI language picks
    // the primary face: -1 = no preference (SC, then JP, then KR).
    int preferredCjkFace{-1};

    std::unordered_map<int, std::unique_ptr<BakedSizeFace>> sizedFaces;

    StbTrueTypeFontEngine() {
        initFromEmbeddedRoboto();
        initDisplayFont();
        initPhosphorIconFont();
        initUnicodeFonts();
    }

    void initFromEmbeddedRoboto() {
        const int offset = stbtt_GetFontOffsetForIndex(g_RobotoRegular, 0);
        fontReady = (stbtt_InitFont(&fontInfo, g_RobotoRegular, offset) != 0);
    }

    void initDisplayFont() {
        const char* kCandidates[] = {
            "assets/fonts/Anton-Regular.ttf",
            "../assets/fonts/Anton-Regular.ttf",
            "/home/user/SakuraEngine/assets/fonts/Anton-Regular.ttf",
        };
        for (const char* path : kCandidates) {
            std::ifstream in(path, std::ios::binary | std::ios::ate);
            if (!in) continue;
            const auto sz = static_cast<std::size_t>(in.tellg());
            if (sz == 0u) continue;
            in.seekg(0, std::ios::beg);
            displayFontData.resize(sz);
            if (!in.read(reinterpret_cast<char*>(displayFontData.data()), static_cast<std::streamsize>(sz))) {
                displayFontData.clear();
                continue;
            }
            if (stbtt_InitFont(&displayInfo, displayFontData.data(), 0) != 0) {
                displayReady = true;
                break;
            }
            displayFontData.clear();
        }
    }

    void initPhosphorIconFont() {
        const char* kCandidates[] = {
            "assets/fonts/Phosphor.ttf",
            "../assets/fonts/Phosphor.ttf",
            "/home/user/SakuraEngine/assets/fonts/Phosphor.ttf",
        };
        for (const char* path : kCandidates) {
            std::ifstream in(path, std::ios::binary | std::ios::ate);
            if (!in) continue;
            const auto sz = static_cast<std::size_t>(in.tellg());
            in.seekg(0, std::ios::beg);
            phosphorFontData.resize(sz);
            if (in.read(reinterpret_cast<char*>(phosphorFontData.data()), static_cast<std::streamsize>(sz))) {
                phosphorReady = (stbtt_InitFont(&phosphorInfo, phosphorFontData.data(), 0) != 0);
                if (phosphorReady) break;
            }
        }
    }

    void initUnicodeFonts() {
        static const char* kFontFiles[kCjkFaceCount] = {
            "NotoSansJP-CJK.ttf", "NotoSansSC-CJK.ttf", "NotoSansKR-CJK.ttf"};
        for (int i = 0; i < kCjkFaceCount; ++i) {
            const std::string rel = std::string("assets/fonts/") + kFontFiles[i];
            const std::string candidates[] = {rel, "../" + rel, "/home/user/SakuraEngine/" + rel};
            for (const std::string& path : candidates) {
                std::ifstream in(path, std::ios::binary | std::ios::ate);
                if (!in) continue;
                const auto sz = static_cast<std::size_t>(in.tellg());
                if (sz == 0u) continue;
                in.seekg(0, std::ios::beg);
                cjkFaces[i].data.resize(sz);
                if (!in.read(reinterpret_cast<char*>(cjkFaces[i].data.data()), static_cast<std::streamsize>(sz))) {
                    cjkFaces[i].data.clear();
                    continue;
                }
                if (stbtt_InitFont(&cjkFaces[i].info, cjkFaces[i].data.data(), 0) != 0) {
                    cjkFaces[i].ready = true;
                    break;
                }
                cjkFaces[i].data.clear();
            }
        }
    }

    bool anyUnicodeFaceReady() const noexcept {
        for (int i = 0; i < kCjkFaceCount; ++i) {
            if (cjkFaces[i].ready) return true;
        }
        return false;
    }

    std::uint32_t loadedUnicodeFaceCount() const noexcept {
        std::uint32_t count = 0u;
        for (int i = 0; i < kCjkFaceCount; ++i) {
            if (cjkFaces[i].ready) ++count;
        }
        return count;
    }

    std::uint32_t packedUnicodeGlyphCount() const noexcept {
        std::unordered_map<std::uint32_t, bool> seen;
        for (const auto& [size, face] : sizedFaces) {
            (void)size;
            for (const auto& [cp, metric] : face->unicodeGlyphs) {
                if (metric.valid) seen[cp] = true;
            }
        }
        return static_cast<std::uint32_t>(seen.size());
    }

    std::vector<std::string> unicodeFaceNames() const {
        static const char* kNames[kCjkFaceCount] = {
            "NotoSansJP-CJK.ttf", "NotoSansSC-CJK.ttf", "NotoSansKR-CJK.ttf"};
        std::vector<std::string> names;
        for (int i = 0; i < kCjkFaceCount; ++i) {
            if (cjkFaces[i].ready) names.emplace_back(kNames[i]);
        }
        return names;
    }

    void setLanguageHint(const std::string& langCode) {
        if (langCode == "ja") preferredCjkFace = 0;
        else if (langCode == "zh") preferredCjkFace = 1;
        else if (langCode == "ko") preferredCjkFace = 2;
        else preferredCjkFace = -1;
    }

    // Picks the face that actually owns this codepoint: Hangul -> KR, then SC
    // (simplified shapes), then JP (kana + Japanese kanji forms).
    int unicodeFaceFor(std::uint32_t cp) const noexcept {
        // Kana only exist in the JP face and Hangul only in the KR face; shared Han
        // codepoints follow the active UI language so 直/骨 keep their regional shapes.
        int order[kCjkFaceCount];
        if (cp >= 0xAC00u && cp <= 0xD7A3u) { order[0] = 2; order[1] = 1; order[2] = 0; }
        else if (cp >= 0x3040u && cp <= 0x30FFu) { order[0] = 0; order[1] = 1; order[2] = 2; }
        else {
            const int first = (preferredCjkFace >= 0 && preferredCjkFace < kCjkFaceCount) ? preferredCjkFace : 1;
            int cursor = 0;
            order[cursor++] = first;
            for (int candidate = 0; candidate < kCjkFaceCount; ++candidate) {
                if (candidate != first) order[cursor++] = candidate;
            }
        }
        for (int i = 0; i < kCjkFaceCount; ++i) {
            const int idx = order[i];
            if (!cjkFaces[idx].ready) continue;
            if (stbtt_FindGlyphIndex(&cjkFaces[idx].info, static_cast<int>(cp)) != 0) return idx;
        }
        return -1;
    }

    // Lazily rasterises one Unicode codepoint into the face's CJK band.
    // Returns false when the glyph is unavailable or the atlas band is full.
    bool ensureUnicodeGlyph(BakedSizeFace& face, std::uint32_t cp) {
        if (cp < 0x80u) return false;
        const auto known = face.unicodeGlyphs.find(cp);
        if (known != face.unicodeGlyphs.end()) return known->second.valid;
        if (face.cjkAtlasFull) return false;
        const int faceIdx = unicodeFaceFor(cp);
        IconGlyphMetric gm{};
        if (faceIdx < 0) {
            face.unicodeGlyphs.emplace(cp, gm); // mark unavailable, never retried
            return false;
        }
        const stbtt_fontinfo& info = cjkFaces[faceIdx].info;
        const float scale = stbtt_ScaleForPixelHeight(&info, static_cast<float>(face.pixelSize));
        const int glyphIdx = stbtt_FindGlyphIndex(&info, static_cast<int>(cp));
        if (glyphIdx == 0) {
            face.unicodeGlyphs.emplace(cp, gm);
            return false;
        }
        int ix0 = 0, iy0 = 0, ix1 = 0, iy1 = 0;
        stbtt_GetGlyphBitmapBox(&info, glyphIdx, scale, scale, &ix0, &iy0, &ix1, &iy1);
        const int gw = ix1 - ix0;
        const int gh = iy1 - iy0;
        int advW = 0, lsb = 0;
        stbtt_GetGlyphHMetrics(&info, glyphIdx, &advW, &lsb);

        if (gw > 0 && gh > 0) {
            if (face.cjkPenX + gw + 1 > BakedSizeFace::kAtlasW) {
                face.cjkPenX = 0;
                face.cjkPenY += face.cjkRowHeight + 1;
                face.cjkRowHeight = 0;
            }
            if (face.cjkPenY + gh + 1 > BakedSizeFace::kAtlasH) {
                face.cjkAtlasFull = true;
                face.unicodeGlyphs.emplace(cp, gm);
                return false;
            }
            std::vector<unsigned char> glyphAlpha(static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh), 0u);
            stbtt_MakeGlyphBitmap(&info, glyphAlpha.data(), gw, gh, gw, scale, scale, glyphIdx);
            for (int row = 0; row < gh; ++row) {
                const std::size_t dstRow = static_cast<std::size_t>(face.cjkPenY + row) * BakedSizeFace::kAtlasW;
                for (int col = 0; col < gw; ++col) {
                    const Rml::byte a = glyphAlpha[static_cast<std::size_t>(row) * static_cast<std::size_t>(gw) + static_cast<std::size_t>(col)];
                    if (a == 0u) continue;
                    const std::size_t dst = (dstRow + static_cast<std::size_t>(face.cjkPenX + col)) * 4u;
                    face.rgbaPremul[dst + 0u] = a;
                    face.rgbaPremul[dst + 1u] = a;
                    face.rgbaPremul[dst + 2u] = a;
                    face.rgbaPremul[dst + 3u] = a;
                }
            }
            gm.valid = true;
            gm.w = static_cast<float>(gw);
            gm.h = static_cast<float>(gh);
            gm.xoff = static_cast<float>(ix0);
            gm.yoff = static_cast<float>(iy0);
            gm.xadvance = std::max(gm.w, static_cast<float>(advW) * scale);
            gm.u0 = static_cast<float>(face.cjkPenX) / static_cast<float>(BakedSizeFace::kAtlasW);
            gm.v0 = static_cast<float>(face.cjkPenY) / static_cast<float>(BakedSizeFace::kAtlasH);
            gm.u1 = static_cast<float>(face.cjkPenX + gw) / static_cast<float>(BakedSizeFace::kAtlasW);
            gm.v1 = static_cast<float>(face.cjkPenY + gh) / static_cast<float>(BakedSizeFace::kAtlasH);
            face.cjkPenX += gw + 1;
            face.cjkRowHeight = std::max(face.cjkRowHeight, gh);
        } else {
            // Space-like glyph: advance only.
            gm.valid = true;
            gm.w = 0.0f;
            gm.h = 0.0f;
            gm.xadvance = static_cast<float>(advW) * scale;
        }
        face.unicodeGlyphs[cp] = gm;
        return gm.valid;
    }

    // Re-issues the atlas texture after new glyphs were packed, so RmlUi uploads
    // the enlarged glyph set on the next draw.
    void refreshAtlasTexture(BakedSizeFace& face) {
        const Rml::byte* rawPtr = face.rgbaPremul.data();
        const std::size_t rawLen = face.rgbaPremul.size();
        face.texSource = Rml::CallbackTextureSource(
            [rawPtr, rawLen](const Rml::CallbackTextureInterface& texIface) -> bool {
                return texIface.GenerateTexture(
                    Rml::Span<const Rml::byte>(rawPtr, rawLen),
                    Rml::Vector2i(BakedSizeFace::kAtlasW, BakedSizeFace::kAtlasH));
            });
    }

    // Fills width/glyph lookup for one codepoint, packing it into the CJK band on
    // first use. `packedAny` lets the caller re-upload the atlas exactly once.
    const IconGlyphMetric* unicodeGlyphFor(BakedSizeFace& face, std::uint32_t cp, bool& packedAny) {
        if (cp < 0x80u) return nullptr;
        const auto it = face.unicodeGlyphs.find(cp);
        if (it != face.unicodeGlyphs.end()) return it->second.valid ? &it->second : nullptr;
        packedAny = ensureUnicodeGlyph(face, cp) || packedAny;
        const auto fresh = face.unicodeGlyphs.find(cp);
        return (fresh != face.unicodeGlyphs.end() && fresh->second.valid) ? &fresh->second : nullptr;
    }

    bool LoadFontFace(const Rml::String& file_name, int /*face_index*/, bool /*fallback_face*/, Rml::Style::FontWeight /*weight*/) override {
        std::ifstream in(file_name, std::ios::binary | std::ios::ate);
        if (!in) return fontReady;
        const auto sz = static_cast<std::size_t>(in.tellg());
        in.seekg(0, std::ios::beg);
        customFontData.resize(sz);
        if (!in.read(reinterpret_cast<char*>(customFontData.data()), static_cast<std::streamsize>(sz))) return fontReady;
        if (stbtt_InitFont(&fontInfo, customFontData.data(), 0) != 0) {
            fontReady = true;
            sizedFaces.clear();
        }
        return fontReady;
    }

    bool LoadFontFace(const Rml::String& file_name, int face_index, const Rml::String& /*family*/,
                      Rml::Style::FontStyle /*style*/, Rml::Style::FontWeight weight, bool fallback_face) override {
        return LoadFontFace(file_name, face_index, fallback_face, weight);
    }

    bool LoadFontFace(Rml::Span<const Rml::byte> data, int /*face_index*/, const Rml::String& /*family*/,
                      Rml::Style::FontStyle /*style*/, Rml::Style::FontWeight /*weight*/, bool /*fallback_face*/) override {
        if (!data.empty()) {
            customFontData.assign(data.begin(), data.end());
            if (stbtt_InitFont(&fontInfo, customFontData.data(), 0) != 0) {
                fontReady = true;
                sizedFaces.clear();
            }
        }
        return fontReady;
    }

    BakedSizeFace* getOrBakeSize(int sizePx, bool bold = false) {
        if (!fontReady) initFromEmbeddedRoboto();
        const int clampedPx = std::clamp(sizePx, 8, 64);
        const int key = clampedPx * 2 + (bold ? 1 : 0);
        auto it = sizedFaces.find(key);
        if (it != sizedFaces.end()) return it->second.get();

        auto face = std::make_unique<BakedSizeFace>();
        face->pixelSize = clampedPx;
        // Bold requests bake the real display cut when it is present; only a missing
        // Anton file falls back to stamped Roboto quads.
        const bool useDisplayFace = bold && displayReady;
        face->syntheticBold = bold && !useDisplayFace;
        const unsigned char* fontBytes = customFontData.empty() ? g_RobotoRegular : customFontData.data();
        const stbtt_fontinfo* bakeFace = &fontInfo;
        if (useDisplayFace) {
            fontBytes = displayFontData.data();
            bakeFace = &displayInfo;
        }

        const float scale = stbtt_ScaleForPixelHeight(bakeFace, static_cast<float>(clampedPx));
        int ascent = 0, descent = 0, lineGap = 0;
        stbtt_GetFontVMetrics(bakeFace, &ascent, &descent, &lineGap);

        face->metrics.size = clampedPx;
        face->metrics.ascent = static_cast<float>(ascent) * scale;
        face->metrics.descent = static_cast<float>(-descent) * scale;
        face->metrics.line_spacing = static_cast<float>(ascent - descent + lineGap) * scale;
        face->metrics.x_height = face->metrics.ascent * 0.55f;
        face->metrics.underline_position = face->metrics.descent * 0.45f;
        face->metrics.underline_thickness = std::max(1.0f, static_cast<float>(clampedPx) * 0.07f);
        face->metrics.has_ellipsis = false;

        std::vector<unsigned char> alphaBitmap(static_cast<std::size_t>(BakedSizeFace::kAtlasW * BakedSizeFace::kAtlasH), 0u);
        stbtt_BakeFontBitmap(fontBytes, 0, static_cast<float>(clampedPx),
                             alphaBitmap.data(), BakedSizeFace::kAtlasW, BakedSizeFace::kAsciiH,
                             BakedSizeFace::kFirstChar, BakedSizeFace::kCharCount, face->cdata);

        // Bake Phosphor vector icons into bottom 1024x256 (16x4 grid of 64x64 cells)
        if (phosphorReady) {
            const float iconScale = stbtt_ScaleForPixelHeight(&phosphorInfo, static_cast<float>(clampedPx) * 1.08f);
            for (int idx = 0; idx < kPhosphorCount && idx < 64; ++idx) {
                const std::uint32_t cp = kPhosphorIcons[idx];
                const int glyphIdx = stbtt_FindGlyphIndex(&phosphorInfo, static_cast<int>(cp));
                if (glyphIdx == 0) continue;

                const int cellX = (idx % 16) * 64 + 4;
                const int cellY = BakedSizeFace::kIconBandY + (idx / 16) * 64 + 4;
                int ix0 = 0, iy0 = 0, ix1 = 0, iy1 = 0;
                stbtt_GetGlyphBitmapBox(&phosphorInfo, glyphIdx, iconScale, iconScale, &ix0, &iy0, &ix1, &iy1);
                const int gw = std::clamp(ix1 - ix0, 0, 56);
                const int gh = std::clamp(iy1 - iy0, 0, 56);
                if (gw > 0 && gh > 0) {
                    unsigned char* dst = alphaBitmap.data() + cellY * BakedSizeFace::kAtlasW + cellX;
                    stbtt_MakeGlyphBitmap(&phosphorInfo, dst, gw, gh, BakedSizeFace::kAtlasW, iconScale, iconScale, glyphIdx);

                    int advW = 0, lsb = 0;
                    stbtt_GetGlyphHMetrics(&phosphorInfo, glyphIdx, &advW, &lsb);
                    IconGlyphMetric gm{};
                    gm.valid = true;
                    gm.w = static_cast<float>(gw);
                    gm.h = static_cast<float>(gh);
                    gm.xoff = static_cast<float>(ix0);
                    gm.yoff = static_cast<float>(iy0) + static_cast<float>(clampedPx) * 0.10f;
                    gm.xadvance = std::max(gm.w + 2.0f, static_cast<float>(advW) * iconScale);
                    gm.u0 = static_cast<float>(cellX) / static_cast<float>(BakedSizeFace::kAtlasW);
                    gm.v0 = static_cast<float>(cellY) / static_cast<float>(BakedSizeFace::kAtlasH);
                    gm.u1 = static_cast<float>(cellX + gw) / static_cast<float>(BakedSizeFace::kAtlasW);
                    gm.v1 = static_cast<float>(cellY + gh) / static_cast<float>(BakedSizeFace::kAtlasH);
                    face->phosphorGlyphs[cp] = gm;
                }
            }
        }

        face->rgbaPremul.resize(alphaBitmap.size() * 4u);
        for (std::size_t i = 0u; i < alphaBitmap.size(); ++i) {
            const Rml::byte a = alphaBitmap[i];
            // Premultiplied white glyph texels so vertex colour multiplies cleanly!
            face->rgbaPremul[i * 4u + 0u] = a;
            face->rgbaPremul[i * 4u + 1u] = a;
            face->rgbaPremul[i * 4u + 2u] = a;
            face->rgbaPremul[i * 4u + 3u] = a;
        }

        const Rml::byte* rawPtr = face->rgbaPremul.data();
        const std::size_t rawLen = face->rgbaPremul.size();
        face->texSource = Rml::CallbackTextureSource(
            [rawPtr, rawLen](const Rml::CallbackTextureInterface& texIface) -> bool {
                return texIface.GenerateTexture(
                    Rml::Span<const Rml::byte>(rawPtr, rawLen),
                    Rml::Vector2i(BakedSizeFace::kAtlasW, BakedSizeFace::kAtlasH));
            });

        BakedSizeFace* ptr = face.get();
        sizedFaces.emplace(key, std::move(face));
        return ptr;
    }

    Rml::FontFaceHandle GetFontFaceHandle(const Rml::String& /*family*/, Rml::Style::FontStyle /*style*/,
                                          Rml::Style::FontWeight weight, int size) override {
        return reinterpret_cast<Rml::FontFaceHandle>(
            getOrBakeSize(size, static_cast<std::uint16_t>(weight) >= 600u));
    }

    Rml::FontEffectsHandle PrepareFontEffects(Rml::FontFaceHandle /*handle*/, const Rml::FontEffectList& /*effects*/) override {
        return 0;
    }

    const Rml::FontMetrics& GetFontMetrics(Rml::FontFaceHandle handle) override {
        static Rml::FontMetrics fallback{};
        auto* f = reinterpret_cast<BakedSizeFace*>(handle);
        return (f != nullptr) ? f->metrics : fallback;
    }

    int GetStringWidth(Rml::FontFaceHandle handle, Rml::StringView string,
                       const Rml::TextShapingContext& shaping, Rml::Character /*prior*/) override {
        auto* f = reinterpret_cast<BakedSizeFace*>(handle);
        if (f == nullptr) return 0;
        float x = 0.0f, y = 0.0f;
        bool packedAny = false;
        const char* p = string.begin();
        const char* end = string.end();
        while (p < end) {
            std::uint32_t cp = decodeUtf8Next(p, end);
            const auto iconIt = f->phosphorGlyphs.find(cp);
            if (iconIt != f->phosphorGlyphs.end() && iconIt->second.valid) {
                x += iconIt->second.xadvance + shaping.letter_spacing;
                continue;
            }
            if (const IconGlyphMetric* uni = unicodeGlyphFor(*f, cp, packedAny)) {
                x += uni->xadvance + shaping.letter_spacing;
                continue;
            }
            if (cp < 32u || cp >= 128u) cp = '?';
            stbtt_aligned_quad q{};
            stbtt_GetBakedQuad(f->cdata, BakedSizeFace::kAtlasW, BakedSizeFace::kAtlasH,
                               static_cast<int>(cp) - BakedSizeFace::kFirstChar, &x, &y, &q, 1);
            x += shaping.letter_spacing;
        }
        if (packedAny) refreshAtlasTexture(*f);
        // The synthetic bold copy is stamped one pixel to the right, so the run is 1px wider.
        return static_cast<int>(std::ceil(x + (f->syntheticBold ? 1.0f : 0.0f)));
    }

    int GenerateString(Rml::RenderManager& render_manager, Rml::FontFaceHandle face_handle,
                       Rml::FontEffectsHandle /*effects*/, Rml::StringView string,
                       Rml::Vector2f position, Rml::ColourbPremultiplied colour, float /*opacity*/,
                       const Rml::TextShapingContext& shaping, Rml::TexturedMeshList& mesh_list) override {
        auto* f = reinterpret_cast<BakedSizeFace*>(face_handle);
        if (f == nullptr) return 0;

        // Pre-pass: make sure every non-ASCII codepoint in the run has a glyph
        // packed, then upload the atlas once before recording quads.
        {
            bool packedAny = false;
            const char* scan = string.begin();
            while (scan < string.end()) {
                const std::uint32_t cp = decodeUtf8Next(scan, string.end());
                (void)unicodeGlyphFor(*f, cp, packedAny);
            }
            if (packedAny) refreshAtlasTexture(*f);
        }

        Rml::TexturedMesh tm{};
        tm.texture = f->texSource.GetTexture(render_manager);

        float x = position.x;
        float y = position.y;
        bool packedUnused = false; // already flushed by the pre-pass above
        const char* p = string.begin();
        const char* end = string.end();

        while (p < end) {
            std::uint32_t cp = decodeUtf8Next(p, end);
            stbtt_aligned_quad q{};
            const auto iconIt = f->phosphorGlyphs.find(cp);
            if (iconIt != f->phosphorGlyphs.end() && iconIt->second.valid) {
                const IconGlyphMetric& gm = iconIt->second;
                q.x0 = std::floor(x + gm.xoff + 0.5f);
                q.y0 = std::floor(y + gm.yoff + 0.5f);
                q.x1 = q.x0 + gm.w;
                q.y1 = q.y0 + gm.h;
                q.s0 = gm.u0;
                q.t0 = gm.v0;
                q.s1 = gm.u1;
                q.t1 = gm.v1;
                x += gm.xadvance + shaping.letter_spacing;
            } else if (const IconGlyphMetric* uni = unicodeGlyphFor(*f, cp, packedUnused)) {
                if (uni->w > 0.0f && uni->h > 0.0f) {
                    q.x0 = std::floor(x + uni->xoff + 0.5f);
                    q.y0 = std::floor(y + uni->yoff + 0.5f);
                    q.x1 = q.x0 + uni->w;
                    q.y1 = q.y0 + uni->h;
                    q.s0 = uni->u0;
                    q.t0 = uni->v0;
                    q.s1 = uni->u1;
                    q.t1 = uni->v1;
                }
                x += uni->xadvance + shaping.letter_spacing;
            } else {
                if (cp < 32u || cp >= 128u) cp = '?';
                stbtt_GetBakedQuad(f->cdata, BakedSizeFace::kAtlasW, BakedSizeFace::kAtlasH,
                                   static_cast<int>(cp) - BakedSizeFace::kFirstChar, &x, &y, &q, 1);
                x += shaping.letter_spacing;
            }

            const int baseV = static_cast<int>(tm.mesh.vertices.size());
            tm.mesh.vertices.push_back({{q.x0, q.y0}, colour, {q.s0, q.t0}});
            tm.mesh.vertices.push_back({{q.x1, q.y0}, colour, {q.s1, q.t0}});
            tm.mesh.vertices.push_back({{q.x1, q.y1}, colour, {q.s1, q.t1}});
            tm.mesh.vertices.push_back({{q.x0, q.y1}, colour, {q.s0, q.t1}});

            tm.mesh.indices.push_back(baseV + 0);
            tm.mesh.indices.push_back(baseV + 1);
            tm.mesh.indices.push_back(baseV + 2);
            tm.mesh.indices.push_back(baseV + 0);
            tm.mesh.indices.push_back(baseV + 2);
            tm.mesh.indices.push_back(baseV + 3);
        }

        if (f->syntheticBold && !tm.mesh.indices.empty()) {
            // Two extra stamps (+1px x, +0px y) and (+1px x, +1px y) close the diagonal
            // gaps a single right-shift leaves, which reads as a genuine semibold.
            const auto baseVertices = tm.mesh.vertices;
            const auto baseIndices = tm.mesh.indices;
            for (const Rml::Vector2f shift : {Rml::Vector2f{1.0f, 0.0f}, Rml::Vector2f{1.0f, 1.0f}}) {
                const int base = static_cast<int>(tm.mesh.vertices.size());
                for (Rml::Vertex v : baseVertices) {
                    v.position.x += shift.x;
                    v.position.y += shift.y;
                    tm.mesh.vertices.push_back(v);
                }
                for (int idx : baseIndices) tm.mesh.indices.push_back(base + idx);
            }
        }

        if (!tm.mesh.indices.empty()) {
            mesh_list.push_back(std::move(tm));
        }
        return static_cast<int>(std::ceil(x - position.x));
    }

    int GetVersion(Rml::FontFaceHandle /*handle*/) override { return 1; }
    void ReleaseFontResources() override { sizedFaces.clear(); }
};

// ============================================================================
// 3. Custom Premultiplied-Alpha Rml::RenderInterface -> ImageRGBA8 Compositor
// ============================================================================
class SakuraRmlRenderInterface final : public Rml::RenderInterface {
public:
    struct CompiledGeo {
        std::vector<Rml::Vertex> verts;
        std::vector<int> indices;
    };
    struct StoredTex {
        int w{0}, h{0};
        std::vector<Rml::byte> rgbaPremul;
    };

    std::uintptr_t nextGeoId{1};
    std::uintptr_t nextTexId{1};
    std::unordered_map<Rml::CompiledGeometryHandle, CompiledGeo> geometries;
    std::unordered_map<Rml::TextureHandle, StoredTex> textures;

    renderer::ImageRGBA8* activeTarget{nullptr};
    RmlGpuDrawStream* activeGpuStream{nullptr};
    bool scissorEnabled{false};
    Rml::Rectanglei scissorRect{};
    bool hasTransform{false};
    Rml::Matrix4f transformMat = Rml::Matrix4f::Identity();

    std::uint32_t frameDrawCalls{0};
    std::uint32_t frameTriangles{0};

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices) override {
        const Rml::CompiledGeometryHandle h = nextGeoId++;
        CompiledGeo g{};
        g.verts.assign(vertices.begin(), vertices.end());
        g.indices.assign(indices.begin(), indices.end());
        geometries.emplace(h, std::move(g));
        return h;
    }

    void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override {
        geometries.erase(geometry);
    }

    // File textures (UI sprites / ornaments) are decoded with stb_image, alpha-premultiplied
    // -- RmlUi decorators expect premultiplied RGBA -- and handed to GenerateTexture, so the
    // software rasteriser and the Vulkan 2D stream consume exactly the same texels.
    Rml::TextureHandle LoadTexture(Rml::Vector2i& texture_dimensions, const Rml::String& source) override {
        texture_dimensions = {1, 1};
        const std::string path = std::string(source.c_str());
        int w = 0, h = 0, channels = 0;
        unsigned char* pixels = stbi_load(path.c_str(), &w, &h, &channels, 4);
        if (pixels == nullptr || w <= 0 || h <= 0) {
            std::fprintf(stderr, "[rmlui] texture load failed: '%s' (%s)\n", path.c_str(), stbi_failure_reason());
            if (pixels != nullptr) stbi_image_free(pixels);
            const Rml::byte white[4] = {255, 255, 255, 255};
            return GenerateTexture(Rml::Span<const Rml::byte>(white, 4), texture_dimensions);
        }
        std::vector<Rml::byte> premul(static_cast<std::size_t>(w) * h * 4u);
        for (std::size_t i = 0; i + 3 < premul.size(); i += 4u) {
            const std::uint32_t a = pixels[i + 3];
            premul[i + 0] = static_cast<Rml::byte>((pixels[i + 0] * a + 127u) / 255u);
            premul[i + 1] = static_cast<Rml::byte>((pixels[i + 1] * a + 127u) / 255u);
            premul[i + 2] = static_cast<Rml::byte>((pixels[i + 2] * a + 127u) / 255u);
            premul[i + 3] = static_cast<Rml::byte>(a);
        }
        stbi_image_free(pixels);
        texture_dimensions = {w, h};
        return GenerateTexture(Rml::Span<const Rml::byte>(premul.data(), premul.size()), texture_dimensions);
    }

    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i source_dimensions) override {
        const Rml::TextureHandle h = nextTexId++;
        StoredTex t{};
        t.w = source_dimensions.x;
        t.h = source_dimensions.y;
        t.rgbaPremul.assign(source.begin(), source.end());
        textures.emplace(h, std::move(t));
        return h;
    }

    void ReleaseTexture(Rml::TextureHandle texture) override {
        textures.erase(texture);
    }

    void EnableScissorRegion(bool enable) override { scissorEnabled = enable; }
    void SetScissorRegion(Rml::Rectanglei region) override { scissorRect = region; }

    void SetTransform(const Rml::Matrix4f* transform) override {
        if (transform != nullptr) {
            hasTransform = true;
            transformMat = *transform;
        } else {
            hasTransform = false;
            transformMat = Rml::Matrix4f::Identity();
        }
    }

    Rml::Vector2f transformScreenPos(Rml::Vector2f p) const noexcept {
        if (!hasTransform) return p;
        const Rml::Vector4f r = transformMat * Rml::Vector4f(p.x, p.y, 0.0f, 1.0f);
        const float invW = (std::abs(r.w) > 1.0e-5f) ? (1.0f / r.w) : 1.0f;
        return {r.x * invW, r.y * invW};
    }

    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture) override {
        auto git = geometries.find(geometry);
        if (git == geometries.end()) return;
        const CompiledGeo& geo = git->second;
        const StoredTex* tex = nullptr;
        if (texture != 0) {
            auto tit = textures.find(texture);
            if (tit != textures.end()) tex = &tit->second;
        }

        // Hardware GPU 2D vertex/index/scissor stream recording (VulkanRenderer rmlui_2d.{vert,frag} parity)
        if (activeGpuStream != nullptr && !geo.indices.empty()) {
            const int sW = static_cast<int>(activeGpuStream->viewportWidth);
            const int sH = static_cast<int>(activeGpuStream->viewportHeight);
            int sx0 = 0, sy0 = 0, sx1 = sW, sy1 = sH;
            if (scissorEnabled && scissorRect.Valid()) {
                sx0 = std::clamp(scissorRect.Left(), 0, sW);
                sy0 = std::clamp(scissorRect.Top(), 0, sH);
                sx1 = std::clamp(scissorRect.Right(), 0, sW);
                sy1 = std::clamp(scissorRect.Bottom(), 0, sH);
            }
            if (sx1 > sx0 && sy1 > sy0) {
                const auto vtxBase = static_cast<std::uint32_t>(activeGpuStream->vertices.size());
                const auto idxBase = static_cast<std::uint32_t>(activeGpuStream->indices.size());
                activeGpuStream->vertices.reserve(activeGpuStream->vertices.size() + geo.verts.size());
                for (const Rml::Vertex& rv : geo.verts) {
                    const Rml::Vector2f p = transformScreenPos(rv.position + translation);
                    RmlGpuVertex gv{};
                    gv.posPx[0] = p.x;
                    gv.posPx[1] = p.y;
                    gv.uv[0] = rv.tex_coord.x;
                    gv.uv[1] = rv.tex_coord.y;
                    gv.colorPremul[0] = rv.colour.red;
                    gv.colorPremul[1] = rv.colour.green;
                    gv.colorPremul[2] = rv.colour.blue;
                    gv.colorPremul[3] = rv.colour.alpha;
                    activeGpuStream->vertices.push_back(gv);
                }
                activeGpuStream->indices.reserve(activeGpuStream->indices.size() + geo.indices.size());
                for (int idx : geo.indices) {
                    activeGpuStream->indices.push_back(vtxBase + static_cast<std::uint32_t>(idx));
                }
                RmlGpuDrawCommand cmd{};
                cmd.indexOffset = idxBase;
                cmd.indexCount = static_cast<std::uint32_t>(geo.indices.size());
                cmd.textureHandle = static_cast<std::uint64_t>(texture);
                cmd.scissorX = sx0;
                cmd.scissorY = sy0;
                cmd.scissorW = static_cast<std::uint32_t>(sx1 - sx0);
                cmd.scissorH = static_cast<std::uint32_t>(sy1 - sy0);
                activeGpuStream->commands.push_back(cmd);

                if (tex != nullptr && texture != 0) {
                    bool alreadyListed = false;
                    for (const auto& bt : activeGpuStream->boundTextures) {
                        if (bt.textureHandle == static_cast<std::uint64_t>(texture)) {
                            alreadyListed = true;
                            break;
                        }
                    }
                    if (!alreadyListed) {
                        RmlGpuTextureDesc td{};
                        td.textureHandle = static_cast<std::uint64_t>(texture);
                        td.width = static_cast<std::uint32_t>(tex->w);
                        td.height = static_cast<std::uint32_t>(tex->h);
                        td.rgbaPremulPixels = tex->rgbaPremul.data();
                        activeGpuStream->boundTextures.push_back(td);
                    }
                }
                if (activeTarget == nullptr) {
                    ++frameDrawCalls;
                    frameTriangles += static_cast<std::uint32_t>(geo.indices.size() / 3u);
                }
            }
        }

        if (activeTarget == nullptr || activeTarget->width == 0u || activeTarget->height == 0u) return;

        const int fbW = static_cast<int>(activeTarget->width);
        const int fbH = static_cast<int>(activeTarget->height);
        int clipX0 = 0, clipY0 = 0, clipX1 = fbW - 1, clipY1 = fbH - 1;
        if (scissorEnabled && scissorRect.Valid()) {
            clipX0 = std::max(0, scissorRect.Left());
            clipY0 = std::max(0, scissorRect.Top());
            clipX1 = std::min(fbW - 1, scissorRect.Right() - 1);
            clipY1 = std::min(fbH - 1, scissorRect.Bottom() - 1);
        }
        if (clipX0 > clipX1 || clipY0 > clipY1) return;

        ++frameDrawCalls;
        frameTriangles += static_cast<std::uint32_t>(geo.indices.size() / 3u);

        auto edge = [](Rml::Vector2f a, Rml::Vector2f b, Rml::Vector2f c) noexcept {
            return (c.x - a.x) * (b.y - a.y) - (c.y - a.y) * (b.x - a.x);
        };

        for (std::size_t i = 0u; i + 2u < geo.indices.size(); i += 3u) {
            const Rml::Vertex& v0 = geo.verts[static_cast<std::size_t>(geo.indices[i + 0u])];
            const Rml::Vertex& v1 = geo.verts[static_cast<std::size_t>(geo.indices[i + 1u])];
            const Rml::Vertex& v2 = geo.verts[static_cast<std::size_t>(geo.indices[i + 2u])];

            const Rml::Vector2f p0 = transformScreenPos(v0.position + translation);
            const Rml::Vector2f p1 = transformScreenPos(v1.position + translation);
            const Rml::Vector2f p2 = transformScreenPos(v2.position + translation);

            float area = edge(p0, p1, p2);
            if (std::abs(area) < 1.0e-4f) continue;

            const int minX = std::max(clipX0, static_cast<int>(std::floor(std::min({p0.x, p1.x, p2.x}))));
            const int maxX = std::min(clipX1, static_cast<int>(std::ceil(std::max({p0.x, p1.x, p2.x}))));
            const int minY = std::max(clipY0, static_cast<int>(std::floor(std::min({p0.y, p1.y, p2.y}))));
            const int maxY = std::min(clipY1, static_cast<int>(std::ceil(std::max({p0.y, p1.y, p2.y}))));
            if (minX > maxX || minY > maxY) continue;

            const float invArea = 1.0f / area;
            std::uint8_t* fbBytes = activeTarget->pixels.data();

            for (int py = minY; py <= maxY; ++py) {
                for (int px = minX; px <= maxX; ++px) {
                    const Rml::Vector2f pt{static_cast<float>(px) + 0.5f, static_cast<float>(py) + 0.5f};
                    const float w0 = edge(p1, p2, pt) * invArea;
                    const float w1 = edge(p2, p0, pt) * invArea;
                    const float w2 = 1.0f - w0 - w1;
                    if (w0 < -1.0e-4f || w1 < -1.0e-4f || w2 < -1.0e-4f) continue;

                    float sr = (v0.colour.red   * w0 + v1.colour.red   * w1 + v2.colour.red   * w2) * (1.0f / 255.0f);
                    float sg = (v0.colour.green * w0 + v1.colour.green * w1 + v2.colour.green * w2) * (1.0f / 255.0f);
                    float sb = (v0.colour.blue  * w0 + v1.colour.blue  * w1 + v2.colour.blue  * w2) * (1.0f / 255.0f);
                    float sa = (v0.colour.alpha * w0 + v1.colour.alpha * w1 + v2.colour.alpha * w2) * (1.0f / 255.0f);

                    if (tex != nullptr && tex->w > 0 && tex->h > 0) {
                        const float u = clamp(v0.tex_coord.x * w0 + v1.tex_coord.x * w1 + v2.tex_coord.x * w2, 0.0f, 1.0f);
                        const float v = clamp(v0.tex_coord.y * w0 + v1.tex_coord.y * w1 + v2.tex_coord.y * w2, 0.0f, 1.0f);
                        // Bilinear texel fetch for crisp anti-aliased glyph edges
                        const float fx = u * static_cast<float>(tex->w) - 0.5f;
                        const float fy = v * static_cast<float>(tex->h) - 0.5f;
                        const int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, tex->w - 1);
                        const int y0 = std::clamp(static_cast<int>(std::floor(fy)), 0, tex->h - 1);
                        const int x1 = std::min(x0 + 1, tex->w - 1);
                        const int y1 = std::min(y0 + 1, tex->h - 1);
                        const float tx = saturate(fx - std::floor(fx));
                        const float ty = saturate(fy - std::floor(fy));

                        auto sample = [&](int sx, int sy, int ch) -> float {
                            return tex->rgbaPremul[static_cast<std::size_t>((sy * tex->w + sx) * 4 + ch)] * (1.0f / 255.0f);
                        };
                        const float tr = lerp(lerp(sample(x0, y0, 0), sample(x1, y0, 0), tx), lerp(sample(x0, y1, 0), sample(x1, y1, 0), tx), ty);
                        const float tg = lerp(lerp(sample(x0, y0, 1), sample(x1, y0, 1), tx), lerp(sample(x0, y1, 1), sample(x1, y1, 1), tx), ty);
                        const float tb = lerp(lerp(sample(x0, y0, 2), sample(x1, y0, 2), tx), lerp(sample(x0, y1, 2), sample(x1, y1, 2), tx), ty);
                        const float ta = lerp(lerp(sample(x0, y0, 3), sample(x1, y0, 3), tx), lerp(sample(x0, y1, 3), sample(x1, y1, 3), tx), ty);
                        sr *= tr; sg *= tg; sb *= tb; sa *= ta;
                    }

                    if (sa <= 1.0f / 255.0f) continue;
                    const std::size_t dstIdx = static_cast<std::size_t>((py * fbW + px) * 4);
                    const float invSa = 1.0f - sa;
                    fbBytes[dstIdx + 0u] = static_cast<std::uint8_t>(clamp(sr * 255.0f + fbBytes[dstIdx + 0u] * invSa, 0.0f, 255.0f));
                    fbBytes[dstIdx + 1u] = static_cast<std::uint8_t>(clamp(sg * 255.0f + fbBytes[dstIdx + 1u] * invSa, 0.0f, 255.0f));
                    fbBytes[dstIdx + 2u] = static_cast<std::uint8_t>(clamp(sb * 255.0f + fbBytes[dstIdx + 2u] * invSa, 0.0f, 255.0f));
                    fbBytes[dstIdx + 3u] = 255u;
                }
            }
        }
    }
};

// Global RmlUi singleton runtime (Rml::Initialise / Rml::Shutdown are process-global in RmlUi)
struct GlobalRmlRuntime {
    SakuraRmlSystemInterface sysInterface;
    StbTrueTypeFontEngine fontEngine;
    SakuraRmlRenderInterface renderInterface;
    int contextCounter{0};
    bool initialized{false};

    static GlobalRmlRuntime& instance() {
        // Deliberately leaked. RmlUi keeps process-global state (interfaces, font tables, property
        // parsers) whose destruction order against this object is not defined, and on Windows the
        // combination dies with a bare 0xC0000409 after every test has already passed. A
        // process-lifetime singleton that never runs a destructor has nothing to order wrongly.
        static GlobalRmlRuntime* sRuntime = new GlobalRmlRuntime();
        return *sRuntime;
    }

    void ensureInitialized() {
        if (initialized) return;
        Rml::SetSystemInterface(&sysInterface);
        Rml::SetFontEngineInterface(&fontEngine);
        Rml::SetRenderInterface(&renderInterface);
        initialized = Rml::Initialise();
    }
};

const char* kFallbackInlineRml = R"RML(
<rml>
<head>
<style>
body { display: block; font-family: Roboto; font-size: 13px; color: #f8f2fa; margin: 0px; width: 100%; height: 100%; }
div { display: block; }
.top-bar { display: flex; justify-content: space-between; align-items: flex-start; padding: 12px 16px 0px 16px; }
.player-card { width: 31%; max-width: 330px; background-color: #151024d4; border-left-width: 4px; border-left-color: #ff639b; padding: 8px 12px 10px 12px; }
.hero-header { display: flex; justify-content: space-between; margin-bottom: 4px; }
.hero-name { font-size: 15px; color: #ffe8f2; }
.hero-lv { font-size: 11px; color: #ffb3d1; }
.bar-label-row { display: flex; justify-content: space-between; font-size: 11px; color: #d8cbe8; margin-bottom: 2px; }
.gauge-track { display: block; width: 100%; height: 11px; background-color: #2a203ce8; margin-bottom: 6px; }
.hp-fill { display: block; height: 11px; background-color: #ff4f8b; }
.spirit-track { display: block; width: 100%; height: 8px; background-color: #1c243be8; }
.spirit-fill { display: block; height: 8px; background-color: #4ad8ff; }
.telemetry-badge { width: 31%; max-width: 325px; background-color: #141022cf; border-right-width: 4px; border-right-color: #5ee2ff; padding: 8px 12px; text-align: right; }
.stage-tag { display: block; font-size: 13px; color: #ff9ec4; margin-bottom: 3px; }
.tech-line { display: block; font-size: 11px; color: #c9dff5; margin-bottom: 2px; }
.combo-box { display: block; position: absolute; right: 18px; top: 112px; width: 195px; background-color: #22122ed6; border-left-width: 4px; border-left-color: #ffd166; padding: 6px 12px; text-align: right; }
.combo-count { display: block; font-size: 22px; color: #ffd970; }
.combo-rank { display: block; font-size: 11px; color: #ff8fb8; }
.dialogue-frame { display: block; position: absolute; left: 110px; right: 110px; bottom: 14px; background-color: #130f21de; border-top-width: 3px; border-color: #ff79acaa; padding: 8px 16px 10px 16px; }
.speaker-pill { display: block; font-size: 12px; color: #ff94be; margin-bottom: 3px; }
.dialogue-text { display: block; font-size: 13px; color: #f9f3fc; }
</style>
</head>
<body data-model="combat_hud">
    <div class="top-bar">
        <div class="player-card">
            <div class="hero-header"><span class="hero-name">{{heroine_name}}</span><span class="hero-lv">LV.48 // {{anim_state}}</span></div>
            <div class="bar-label-row"><span>HP VITALITY</span><span>{{hp}} / {{max_hp}}</span></div>
            <div class="gauge-track"><div class="hp-fill" data-style-width="hp_percent_style"></div></div>
            <div class="bar-label-row"><span>SAKURA SPIRIT BURST</span><span>{{spirit}}%</span></div>
            <div class="spirit-track"><div class="spirit-fill" data-style-width="spirit_percent_style"></div></div>
        </div>
        <div class="telemetry-badge">
            <div class="stage-tag">{{stage_title}}</div>
            <div class="tech-line">{{bvh_rays_status}}</div>
            <div class="tech-line">{{physics_nav_status}}</div>
            <div class="tech-line">{{net_rollback_status}}</div>
        </div>
    </div>
    <div class="combo-box" data-if="combo_hits > 0"><div class="combo-count">{{combo_hits}} HITS!</div><div class="combo-rank">{{combo_rank}}</div></div>
    <div class="dialogue-frame" data-if="show_dialogue"><div class="speaker-pill">[ {{dialogue_speaker}} // RmlUi 6.2 HTML+CSS ]</div><div class="dialogue-text">{{dialogue_line}}</div></div>
</body>
</rml>
)RML";

} // namespace

struct RmlUiSystem::Impl {
    Rml::Context* context{nullptr};
    Rml::ElementDocument* document{nullptr};
    Rml::DataModelHandle modelHandle{};
    std::string contextName;

    // Bound DataModel backing variables
    Rml::String heroineName{"VICTORIA RUBIN"};
    Rml::String stageTitle{"VERMILION TORII HIGHLANDS"};
    Rml::String animState{"HeavyFinisher_Smear"};
    int hp{920};
    int maxHp{1000};
    Rml::String hpPercentStyle{"92%"};
    int spirit{86};
    Rml::String spiritPercentStyle{"86%"};
    int comboHits{14};
    Rml::String comboRank{"S++ // SAKURA TEMPEST"};
    Rml::String bvhRaysStatus{"BVH Ray-Traced Shadows + RTAO + Hi-Z MDI"};
    Rml::String physicsNavStatus{"Jolt Physics v5 + NavMesh Funnel A*"};
    Rml::String netRollbackStatus{"GGPO Rollback 0f Delay // miniaudio + Ogg"};
    bool showDialogue{true};
    Rml::String dialogueSpeaker{"VICTORIA RUBIN"};
    Rml::String dialogueLine{"\"All shrine barriers cleared!\""};

    RmlUiRenderStats lastStats{};

    ~Impl() {
        if (context != nullptr) {
            if (modelHandle) {
                context->RemoveDataModel("combat_hud");
            }
            Rml::RemoveContext(contextName);
            context = nullptr;
        }
    }
};

RmlUiSystem::RmlUiSystem() : impl_(std::make_unique<Impl>()) {}
RmlUiSystem::~RmlUiSystem() = default;

bool RmlUiSystem::initialize(int width, int height, const std::string& rmlDocumentPath) {
    auto& rt = GlobalRmlRuntime::instance();
    rt.ensureInitialized();
    if (!rt.initialized) return false;

    if (impl_->context != nullptr) {
        impl_->context->RemoveDataModel("combat_hud");
        Rml::RemoveContext(impl_->contextName);
        impl_->context = nullptr;
    }

    impl_->contextName = "sakura_hud_ctx_" + std::to_string(rt.contextCounter++);
    impl_->context = Rml::CreateContext(impl_->contextName, Rml::Vector2i(std::max(64, width), std::max(64, height)));
    if (impl_->context == nullptr) return false;

    // Register Reactive DataModel ("combat_hud") BEFORE loading document!
    if (Rml::DataModelConstructor ctor = impl_->context->CreateDataModel("combat_hud")) {
        ctor.Bind("heroine_name",        &impl_->heroineName);
        ctor.Bind("stage_title",         &impl_->stageTitle);
        ctor.Bind("anim_state",          &impl_->animState);
        ctor.Bind("hp",                  &impl_->hp);
        ctor.Bind("max_hp",              &impl_->maxHp);
        ctor.Bind("hp_percent_style",    &impl_->hpPercentStyle);
        ctor.Bind("spirit",              &impl_->spirit);
        ctor.Bind("spirit_percent_style",&impl_->spiritPercentStyle);
        ctor.Bind("combo_hits",          &impl_->comboHits);
        ctor.Bind("combo_rank",          &impl_->comboRank);
        ctor.Bind("bvh_rays_status",     &impl_->bvhRaysStatus);
        ctor.Bind("physics_nav_status",  &impl_->physicsNavStatus);
        ctor.Bind("net_rollback_status", &impl_->netRollbackStatus);
        ctor.Bind("show_dialogue",       &impl_->showDialogue);
        ctor.Bind("dialogue_speaker",    &impl_->dialogueSpeaker);
        ctor.Bind("dialogue_line",       &impl_->dialogueLine);
        impl_->modelHandle = ctor.GetModelHandle();
    }

    if (std::filesystem::exists(rmlDocumentPath)) {
        impl_->document = impl_->context->LoadDocument(rmlDocumentPath);
    } else {
        impl_->document = impl_->context->LoadDocumentFromMemory(kFallbackInlineRml);
    }

    if (impl_->document == nullptr) return false;
    impl_->document->Show();
    impl_->context->Update();
    impl_->lastStats.documentLoaded = true;
    return true;
}

void RmlUiSystem::resizeViewport(int width, int height) {
    if (impl_->context != nullptr) {
        impl_->context->SetDimensions(Rml::Vector2i(std::max(64, width), std::max(64, height)));
        impl_->context->Update();
    }
}

void RmlUiSystem::updateDataModel(const AnimeHudDataModel& m, float elapsedSeconds) {
    if (impl_->context == nullptr) return;
    GlobalRmlRuntime::instance().sysInterface.elapsed = static_cast<double>(elapsedSeconds);

    impl_->heroineName       = m.heroineName;
    impl_->stageTitle        = m.stageTitle;
    impl_->animState         = m.animState;
    impl_->hp                = std::clamp(m.hp, 0, std::max(1, m.maxHp));
    impl_->maxHp             = std::max(1, m.maxHp);
    const int hpPct          = static_cast<int>(std::round(100.0f * static_cast<float>(impl_->hp) / static_cast<float>(impl_->maxHp)));
    impl_->hpPercentStyle    = std::to_string(hpPct) + "%";
    impl_->spirit            = std::clamp(m.spirit, 0, 100);
    impl_->spiritPercentStyle= std::to_string(impl_->spirit) + "%";
    impl_->comboHits         = m.comboHits;
    impl_->comboRank         = m.comboRank;
    impl_->bvhRaysStatus     = m.bvhRaysStatus;
    impl_->physicsNavStatus  = m.physicsNavStatus;
    impl_->netRollbackStatus = m.netRollbackStatus;
    impl_->showDialogue      = m.showDialogue;
    impl_->dialogueSpeaker   = m.dialogueSpeaker;
    impl_->dialogueLine      = m.dialogueLine;

    if (impl_->modelHandle) {
        impl_->modelHandle.DirtyAllVariables();
    }
    impl_->context->Update();
}

void RmlUiSystem::processMouseMove(int x, int y) {
    if (impl_->context != nullptr) impl_->context->ProcessMouseMove(x, y, 0);
}

void RmlUiSystem::processMouseButtonDown(int buttonIndex) {
    if (impl_->context != nullptr) impl_->context->ProcessMouseButtonDown(buttonIndex, 0);
}

void RmlUiSystem::processMouseButtonUp(int buttonIndex) {
    if (impl_->context != nullptr) impl_->context->ProcessMouseButtonUp(buttonIndex, 0);
}

void RmlUiSystem::renderOverlayOnto(renderer::ImageRGBA8& targetImage) {
    if (impl_->context == nullptr) return;
    if (static_cast<int>(targetImage.width) != impl_->context->GetDimensions().x ||
        static_cast<int>(targetImage.height) != impl_->context->GetDimensions().y) {
        impl_->context->SetDimensions(Rml::Vector2i(static_cast<int>(targetImage.width), static_cast<int>(targetImage.height)));
        impl_->context->Update();
    }

    auto& rt = GlobalRmlRuntime::instance();
    rt.renderInterface.activeTarget = &targetImage;
    rt.renderInterface.frameDrawCalls = 0u;
    rt.renderInterface.frameTriangles = 0u;

    impl_->context->Render();

    rt.renderInterface.activeTarget = nullptr;
    impl_->lastStats.drawCalls = rt.renderInterface.frameDrawCalls;
    impl_->lastStats.trianglesSubmitted = rt.renderInterface.frameTriangles;
    impl_->lastStats.fontGlyphAtlases = static_cast<std::uint32_t>(rt.fontEngine.sizedFaces.size());
    impl_->lastStats.unicodeGlyphsPacked = rt.fontEngine.packedUnicodeGlyphCount();
    impl_->lastStats.unicodeFontFacesLoaded = rt.fontEngine.loadedUnicodeFaceCount();
    impl_->lastStats.documentLoaded = (impl_->document != nullptr);
}

void RmlUiSystem::setDensityIndependentPixelRatio(float dpRatio) {
    if (impl_->context != nullptr) {
        impl_->context->SetDensityIndependentPixelRatio(std::clamp(dpRatio, 0.5f, 4.0f));
        impl_->context->Update();
    }
}

void RmlUiSystem::captureGpuDrawStream(RmlGpuDrawStream& outStream, std::uint32_t fbWidth, std::uint32_t fbHeight) {
    captureExternalContextGpuStream(impl_->context, outStream, fbWidth, fbHeight, impl_->lastStats);
}

RmlUiRenderStats RmlUiSystem::stats() const noexcept {
    return impl_->lastStats;
}

std::vector<std::string> RmlUiSystem::unicodeFaceNames() const {
    return GlobalRmlRuntime::instance().fontEngine.unicodeFaceNames();
}

void RmlUiSystem::setUnicodeLanguageHint(const std::string& langCode) {
    GlobalRmlRuntime::instance().fontEngine.setLanguageHint(langCode);
}

bool RmlUiSystem::ensureGlobalRuntimeInitialized(double elapsedSeconds) {
    auto& rt = GlobalRmlRuntime::instance();
    rt.ensureInitialized();
    rt.sysInterface.elapsed = elapsedSeconds;
    return rt.initialized;
}

std::uint32_t RmlUiSystem::nextContextId() noexcept {
    return GlobalRmlRuntime::instance().contextCounter++;
}

void RmlUiSystem::renderExternalContextOnto(void* rmlContextPtr, renderer::ImageRGBA8& targetImage,
                                            RmlUiRenderStats& outStats) {
    auto* ctx = static_cast<Rml::Context*>(rmlContextPtr);
    if (ctx == nullptr) return;
    if (static_cast<int>(targetImage.width) != ctx->GetDimensions().x ||
        static_cast<int>(targetImage.height) != ctx->GetDimensions().y) {
        ctx->SetDimensions(Rml::Vector2i(static_cast<int>(targetImage.width), static_cast<int>(targetImage.height)));
        ctx->Update();
    }

    auto& rt = GlobalRmlRuntime::instance();
    rt.renderInterface.activeTarget = &targetImage;
    rt.renderInterface.frameDrawCalls = 0u;
    rt.renderInterface.frameTriangles = 0u;

    ctx->Render();

    rt.renderInterface.activeTarget = nullptr;
    outStats.drawCalls = rt.renderInterface.frameDrawCalls;
    outStats.trianglesSubmitted = rt.renderInterface.frameTriangles;
    outStats.fontGlyphAtlases = static_cast<std::uint32_t>(rt.fontEngine.sizedFaces.size());
    outStats.unicodeGlyphsPacked = rt.fontEngine.packedUnicodeGlyphCount();
    outStats.unicodeFontFacesLoaded = rt.fontEngine.loadedUnicodeFaceCount();
    outStats.documentLoaded = (ctx->GetNumDocuments() > 0);
}

void RmlUiSystem::captureExternalContextGpuStream(void* rmlContextPtr, RmlGpuDrawStream& outStream,
                                                  std::uint32_t fbWidth, std::uint32_t fbHeight,
                                                  RmlUiRenderStats& outStats) {
    outStream.clear();
    outStream.viewportWidth = std::max(1u, fbWidth);
    outStream.viewportHeight = std::max(1u, fbHeight);
    auto* ctx = static_cast<Rml::Context*>(rmlContextPtr);
    if (ctx == nullptr) return;
    outStream.dpRatio = ctx->GetDensityIndependentPixelRatio();
    if (static_cast<int>(fbWidth) != ctx->GetDimensions().x ||
        static_cast<int>(fbHeight) != ctx->GetDimensions().y) {
        ctx->SetDimensions(Rml::Vector2i(static_cast<int>(fbWidth), static_cast<int>(fbHeight)));
        ctx->Update();
    }

    auto& rt = GlobalRmlRuntime::instance();
    rt.renderInterface.activeTarget = nullptr;
    rt.renderInterface.activeGpuStream = &outStream;
    rt.renderInterface.frameDrawCalls = 0u;
    rt.renderInterface.frameTriangles = 0u;

    ctx->Render();

    rt.renderInterface.activeGpuStream = nullptr;
    outStats.drawCalls = rt.renderInterface.frameDrawCalls;
    outStats.trianglesSubmitted = rt.renderInterface.frameTriangles;
    outStats.fontGlyphAtlases = static_cast<std::uint32_t>(rt.fontEngine.sizedFaces.size());
    outStats.documentLoaded = (ctx->GetNumDocuments() > 0);
}

} // namespace sakura
