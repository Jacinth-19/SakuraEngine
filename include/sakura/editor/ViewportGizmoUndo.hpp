#pragma once

#include "sakura/core/Math.hpp"
#include "sakura/engine/ECSAnimation.hpp"
#include "sakura/renderer/SoftwareRenderer.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace sakura {

enum class GizmoOperation : std::uint8_t {
    Translate = 0,
    Rotate = 1,
    Scale = 2
};

enum class GizmoAxis : std::uint8_t {
    None = 0,
    X = 1,
    Y = 2,
    Z = 3
};

struct TransformSnapshot {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 eulerRadians{0.0f, 0.0f, 0.0f};
    Vec3 scale{1.0f, 1.0f, 1.0f};
};

class ViewportTransformGizmo {
public:
    GizmoOperation operation{GizmoOperation::Translate};
    GizmoAxis hoveredAxis{GizmoAxis::None};
    GizmoAxis activeAxis{GizmoAxis::None};
    float handleLengthMeters{0.58f};

    // Hit-tests X / Y / Z 3D handles in screen space (returns None if cursor is > thresholdPx away)
    GizmoAxis hitTestHandles(Vec2 mouseScreenPx, Vec2 viewportSizePx,
                             const Mat4& viewProj, Vec3 gizmoWorldOrigin,
                             float thresholdPx = 12.0f) const noexcept;

    void beginDrag(GizmoAxis axis, Vec2 mouseScreenPx, const TransformSnapshot& initialTransform) noexcept;

    TransformSnapshot updateDrag(Vec2 mouseScreenPx, Vec2 viewportSizePx,
                                 const Mat4& viewProj) const noexcept;

    void endDragAndCommit(const std::string& objectName,
                          const TransformSnapshot& finalTransform,
                          std::function<void(const TransformSnapshot&)> applyFn,
                          UndoHistory& history);

    bool isDragging() const noexcept { return dragging_; }

    // Renders crisp RGB X/Y/Z 3D Translate/Rotate/Scale handles onto an ImageRGBA8 viewport!
    void drawOntoImage(renderer::ImageRGBA8& img, const Mat4& viewProj, Vec3 gizmoWorldOrigin) const;

private:
    bool dragging_{false};
    Vec2 dragStartMouse_{};
    TransformSnapshot dragStartTransform_{};
};

// Procedural 3D helper meshes for Phase-4 Shrine Courtyard (Vermilion Torii Gate, Jolt Rigid-Body Crates/Orbs)
MeshData buildVermilionToriiMesh();
MeshData buildJoltRigidBodiesVisualMesh(const struct JoltBodySnapshot* snapshots, std::size_t count);

} // namespace sakura
