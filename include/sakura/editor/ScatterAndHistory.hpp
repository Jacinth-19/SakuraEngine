// SakuraEngine -- editor parity: paint/scatter tooling, a real undo/redo command stack with
// coalescing, and the Vermilion Slab palette the studio chrome now uses.
//
// Wicked's editor has a paint tool and a scene-wide history; this engine had neither (undo only
// covered gizmo drags). Both live here so the behaviour is unit-tested rather than only clickable.

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sakura/core/Math.hpp"

namespace sakura::editor {

// ===========================================================================
// 1. Command stack (undo / redo with coalescing)
// ===========================================================================
struct EditorCommand {
    std::string label;
    std::function<void()> undo;
    std::function<void()> redo;
    // Commands with the same label inside the coalesce window collapse into one history entry,
    // which is what turns a 200-frame slider drag into a single Ctrl+Z.
    bool coalesce = false;
};

class CommandStack {
public:
    explicit CommandStack(std::size_t capacity = 256u);

    // Records a command whose effect is already applied (the common editor case).
    void execute(EditorCommand command, float nowSeconds = 0.0f);
    bool undo();
    bool redo();
    void clear();

    bool canUndo() const noexcept { return !undoStack_.empty(); }
    bool canRedo() const noexcept { return !redoStack_.empty(); }
    std::size_t undoCount() const noexcept { return undoStack_.size(); }
    std::size_t redoCount() const noexcept { return redoStack_.size(); }
    std::string topLabel() const;
    std::string nextRedoLabel() const;
    // Label list, oldest first: what a History panel lists.
    std::vector<std::string> labels() const;

    float coalesceWindowSeconds = 0.4f;
    std::uint64_t executedCount = 0u; // total commands applied (coalesced ones included)

private:
    struct Entry {
        EditorCommand command;
        float timestamp = 0.0f;
    };
    std::size_t capacity_;
    std::vector<Entry> undoStack_;
    std::vector<Entry> redoStack_;
};

// ===========================================================================
// 2. Scatter / paint tool
// ===========================================================================
struct ScatterSettings {
    float brushRadius = 0.45f;
    float densityPerSquareMeter = 9.0f;
    float jitter = 0.4f;          // 0 = perfect grid, 1 = fully random inside the brush
    float minSlopeDegrees = 55.0f; // reject ground steeper than this (instances fall over)
    bool alignToNormal = true;
    float scaleMin = 0.8f;
    float scaleMax = 1.3f;
    std::uint32_t seed = 20260101u;
};

struct ScatterInstance {
    Vec3 position{};
    Vec3 normal{0.0f, 1.0f, 0.0f};
    float scale = 1.0f;
    float yawRadians = 0.0f;
};

class ScatterTool {
public:
    explicit ScatterTool(ScatterSettings settings = {});

    void beginStroke();
    // Stamps the brush at `centre`. Returns how many instances were actually placed.
    std::size_t stamp(Vec3 centre, Vec3 normal);
    // Ends the stroke and pushes a single undo entry for everything it placed.
    void endStroke(CommandStack* history);
    std::size_t eraseWithin(Vec3 centre, float radius);

    const std::vector<ScatterInstance>& instances() const noexcept { return instances_; }
    std::size_t strokeCount() const noexcept { return strokeCount_; }
    std::size_t lastStrokePlaced() const noexcept { return strokePlaced_; }
    std::size_t rejectedBySlope() const noexcept { return rejectedBySlope_; }
    void clear();
    void setSettings(const ScatterSettings& settings) { settings_ = settings; }
    const ScatterSettings& settings() const noexcept { return settings_; }

private:
    float nextRandom01();

    ScatterSettings settings_;
    std::vector<ScatterInstance> instances_;
    std::vector<std::size_t> strokeStartIndices_;
    std::uint32_t rngState_ = 0u;
    std::size_t strokeCount_ = 0u;
    std::size_t strokePlaced_ = 0u;
    std::size_t rejectedBySlope_ = 0u;
};

// ===========================================================================
// 3. Vermilion Slab studio palette
// ===========================================================================
struct UiColor {
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
};

struct VermilionSlabPalette {
    UiColor ink{0.043f, 0.043f, 0.070f, 1.0f};      // #0B0B12
    UiColor panel{0.078f, 0.078f, 0.121f, 1.0f};    // #14141F
    UiColor panelHigh{0.133f, 0.133f, 0.184f, 1.0f};// #22222F
    UiColor cream{0.968f, 0.929f, 0.878f, 1.0f};    // #F7EDE0
    UiColor muted{0.541f, 0.541f, 0.600f, 1.0f};    // #8A8A99
    UiColor crimson{0.898f, 0.149f, 0.247f, 1.0f};  // #E5263F
    UiColor gold{0.961f, 0.725f, 0.231f, 1.0f};     // #F5B93B
    UiColor teal{0.184f, 0.839f, 0.764f, 1.0f};     // #2FD6C3
};

VermilionSlabPalette vermilionSlabPalette();

} // namespace sakura::editor
