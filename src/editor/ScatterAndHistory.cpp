#include "sakura/editor/ScatterAndHistory.hpp"

#include <algorithm>
#include <cmath>
#include <memory>

namespace sakura::editor {
namespace {
inline Vec3 add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 subv(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline float dot3(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float len3(Vec3 a) { return std::sqrt(dot3(a, a)); }
} // namespace

// ===========================================================================
// Command stack
// ===========================================================================
CommandStack::CommandStack(std::size_t capacity) : capacity_(std::max<std::size_t>(1u, capacity)) {}

void CommandStack::execute(EditorCommand command, float nowSeconds) {
    const bool canCoalesce = command.coalesce && !undoStack_.empty() &&
                             undoStack_.back().command.label == command.label &&
                             std::abs(nowSeconds - undoStack_.back().timestamp) <= coalesceWindowSeconds;
    if (canCoalesce) {
        // Keep the original undo (back to the pre-drag state) and the newest redo (the drag's
        // current value), then restart the window.
        Entry& entry = undoStack_.back();
        entry.command.redo = std::move(command.redo);
        entry.timestamp = nowSeconds;
    } else {
        undoStack_.push_back(Entry{std::move(command), nowSeconds});
        while (undoStack_.size() > capacity_) undoStack_.erase(undoStack_.begin());
    }
    redoStack_.clear();
    ++executedCount;
}

bool CommandStack::undo() {
    if (undoStack_.empty()) return false;
    Entry entry = std::move(undoStack_.back());
    undoStack_.pop_back();
    if (entry.command.undo) entry.command.undo();
    redoStack_.push_back(std::move(entry));
    return true;
}

bool CommandStack::redo() {
    if (redoStack_.empty()) return false;
    Entry entry = std::move(redoStack_.back());
    redoStack_.pop_back();
    if (entry.command.redo) entry.command.redo();
    undoStack_.push_back(std::move(entry));
    return true;
}

void CommandStack::clear() {
    undoStack_.clear();
    redoStack_.clear();
}

std::string CommandStack::topLabel() const {
    return undoStack_.empty() ? std::string() : undoStack_.back().command.label;
}

std::string CommandStack::nextRedoLabel() const {
    return redoStack_.empty() ? std::string() : redoStack_.back().command.label;
}

std::vector<std::string> CommandStack::labels() const {
    std::vector<std::string> out;
    out.reserve(undoStack_.size());
    for (const Entry& entry : undoStack_) out.push_back(entry.command.label);
    return out;
}

// ===========================================================================
// Scatter
// ===========================================================================
ScatterTool::ScatterTool(ScatterSettings settings) : settings_(settings), rngState_(settings.seed ? settings.seed : 1u) {}

void ScatterTool::beginStroke() {
    strokeStartIndices_.push_back(instances_.size());
    strokePlaced_ = 0u;
}

float ScatterTool::nextRandom01() {
    rngState_ ^= rngState_ << 13u;
    rngState_ ^= rngState_ >> 17u;
    rngState_ ^= rngState_ << 5u;
    return static_cast<float>(rngState_ % 100000u) / 100000.0f;
}

std::size_t ScatterTool::stamp(Vec3 centre, Vec3 normal) {
    if (strokeStartIndices_.empty()) beginStroke(); // implicit stroke
    const float radius = std::max(0.02f, settings_.brushRadius);
    const float normalLength = len3(normal);
    const Vec3 n = (normalLength > 1.0e-5f) ? Vec3{normal.x / normalLength, normal.y / normalLength,
                                                   normal.z / normalLength}
                                            : Vec3{0.0f, 1.0f, 0.0f};

    const float slopeDegrees = std::acos(std::clamp(n.y, -1.0f, 1.0f)) * 180.0f / 3.14159265f;
    if (slopeDegrees > settings_.minSlopeDegrees) {
        ++rejectedBySlope_;
        return 0u;
    }

    // Candidates on a jittered polar lattice: count follows the brush area so a big brush does not
    // quietly become a 1000-instance spam.
    const float area = 3.14159265f * radius * radius;
    const int count = std::max(1, static_cast<int>(std::lround(area * std::max(0.5f, settings_.densityPerSquareMeter))));
    const float spacing = std::sqrt(area / static_cast<float>(count));
    const int rings = std::max(1, static_cast<int>(std::ceil(radius / spacing)));

    std::size_t placed = 0u;
    Vec3 tangent = (std::abs(n.y) < 0.9f) ? normalize(cross(n, Vec3{0.0f, 1.0f, 0.0f}))
                                          : normalize(cross(n, Vec3{1.0f, 0.0f, 0.0f}));
    const Vec3 bitangent = cross(n, tangent);
    const int gridRadius = rings;
    for (int gz = -gridRadius; gz <= gridRadius; ++gz) {
        for (int gx = -gridRadius; gx <= gridRadius; ++gx) {
            const float jx = (nextRandom01() - 0.5f) * spacing * 2.0f * settings_.jitter;
            const float jz = (nextRandom01() - 0.5f) * spacing * 2.0f * settings_.jitter;
            const float x = static_cast<float>(gx) * spacing + jx;
            const float z = static_cast<float>(gz) * spacing + jz;
            if (x * x + z * z > radius * radius) continue;

            ScatterInstance instance{};
            instance.position = add(centre, add(tangent * x, bitangent * z));
            instance.normal = settings_.alignToNormal ? n : Vec3{0.0f, 1.0f, 0.0f};
            const float t = nextRandom01();
            instance.scale = settings_.scaleMin + (settings_.scaleMax - settings_.scaleMin) * t;
            instance.yawRadians = nextRandom01() * 6.2831853f;

            // Reject instances that land on top of an existing one (a stroke must not double up).
            bool tooClose = false;
            for (const ScatterInstance& existing : instances_) {
                const Vec3 delta = subv(existing.position, instance.position);
                if (dot3(delta, delta) < (spacing * 0.55f) * (spacing * 0.55f)) {
                    tooClose = true;
                    break;
                }
            }
            if (tooClose) continue;
            instances_.push_back(instance);
            ++placed;
        }
    }
    strokePlaced_ += placed;
    return placed;
}

void ScatterTool::endStroke(CommandStack* history) {
    if (strokeStartIndices_.empty()) return;
    const std::size_t start = strokeStartIndices_.back();
    strokeStartIndices_.pop_back();
    ++strokeCount_;
    if (instances_.size() == start || history == nullptr) return;

    auto record = std::make_shared<std::vector<ScatterInstance>>(
        instances_.begin() + static_cast<std::ptrdiff_t>(start), instances_.end());
    history->execute(EditorCommand{
        "Scatter stroke",
        [this, start]() {
            if (start < instances_.size()) instances_.resize(start);
        },
        [this, record, start]() {
            if (instances_.size() > start) instances_.resize(start);
            instances_.insert(instances_.end(), record->begin(), record->end());
        },
        false});
}

std::size_t ScatterTool::eraseWithin(Vec3 centre, float radius) {
    const float r2 = radius * radius;
    const std::size_t before = instances_.size();
    instances_.erase(std::remove_if(instances_.begin(), instances_.end(),
                                    [&](const ScatterInstance& instance) {
                                        const Vec3 delta = subv(instance.position, centre);
                                        return dot3(delta, delta) <= r2;
                                    }),
                     instances_.end());
    return before - instances_.size();
}

void ScatterTool::clear() {
    instances_.clear();
    strokeStartIndices_.clear();
    strokeStartIndices_.clear();
    strokeCount_ = 0u;
    strokePlaced_ = 0u;
    rejectedBySlope_ = 0u;
    rngState_ = settings_.seed ? settings_.seed : 1u;
}

// ===========================================================================
// Palette
// ===========================================================================
VermilionSlabPalette vermilionSlabPalette() { return VermilionSlabPalette{}; }

} // namespace sakura::editor
