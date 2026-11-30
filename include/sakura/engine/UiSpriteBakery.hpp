// SakuraEngine -- procedurally baked UI ornaments.
//
// The art-direction sheet needs a few decorative bitmaps (halftone field, diagonal hatch,
// ink brackets, shrine seal ring, gold flecks). Rather than importing third-party artwork
// with unclear provenance, every ornament here is generated from code at build/capture time
// and written as RGBA8 PNGs, so the repository ships no foreign art asset.

#pragma once

#include <string>
#include <vector>

#include "sakura/renderer/SoftwareRenderer.hpp"

namespace sakura {

enum class UiSpriteKind : std::uint8_t {
    HalftoneDots = 0,
    DiagonalHatch = 1,
    InkBracket = 2,
    SealRing = 3,
    GoldFlecks = 4,
};

struct UiSprite {
    UiSpriteKind kind = UiSpriteKind::HalftoneDots;
    std::string name;          // file stem, e.g. "halftone_dots"
    std::string path;          // written PNG path
    renderer::ImageRGBA8 image;
};

struct UiSpriteBakeResult {
    bool wrote = false;
    std::string directory;
    std::vector<UiSprite> sprites;
    std::string error;
};

const char* uiSpriteKindName(UiSpriteKind kind) noexcept;

// Deterministic: the same seed always produces the same texels, so captures are stable.
renderer::ImageRGBA8 renderUiSprite(UiSpriteKind kind, std::uint32_t seed = 1337u);

// Writes every ornament as `<outDir>/<name>.png`.
UiSpriteBakeResult bakeUiSprites(const std::string& outDir, std::uint32_t seed = 1337u);

// Contact sheet of all ornaments, used by the `--capture-v010` showcase.
renderer::ImageRGBA8 composeUiSpriteSheet(const std::vector<UiSprite>& sprites,
                                          std::uint32_t cellSize = 128u);

} // namespace sakura
