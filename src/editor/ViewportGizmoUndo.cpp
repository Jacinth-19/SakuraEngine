#include "sakura/editor/ViewportGizmoUndo.hpp"
#include "sakura/engine/JoltPhysicsSystem.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sakura {

namespace {

bool projectPoint(const Mat4& viewProj, Vec3 worldPos, float w, float h, Vec2& outPx) noexcept {
    const Vec4 c = viewProj * Vec4{worldPos.x, worldPos.y, worldPos.z, 1.0f};
    if (c.w <= 0.08f) return false;
    const float invW = 1.0f / c.w;
    outPx.x = (c.x * invW * 0.5f + 0.5f) * w;
    outPx.y = (c.y * invW * 0.5f + 0.5f) * h;
    return true;
}

float distToSegment2D(Vec2 p, Vec2 a, Vec2 b) noexcept {
    const Vec2 ab = b - a;
    const float len2 = ab.x * ab.x + ab.y * ab.y;
    if (len2 < 1.0e-5f) return length(p - a);
    const float t = clamp(((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / len2, 0.0f, 1.0f);
    return length(p - (a + ab * t));
}

void drawThickLine(renderer::ImageRGBA8& img, Vec2 a, Vec2 b, Vec4 rgba, float thickness) {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 0.5f) return;
    const int x0 = std::max(0, static_cast<int>(std::floor(std::min(a.x, b.x) - thickness - 1.0f)));
    const int x1 = std::min(static_cast<int>(img.width) - 1, static_cast<int>(std::ceil(std::max(a.x, b.x) + thickness + 1.0f)));
    const int y0 = std::max(0, static_cast<int>(std::floor(std::min(a.y, b.y) - thickness - 1.0f)));
    const int y1 = std::min(static_cast<int>(img.height) - 1, static_cast<int>(std::ceil(std::max(a.y, b.y) + thickness + 1.0f)));

    for (int py = y0; py <= y1; ++py) {
        for (int px = x0; px <= x1; ++px) {
            const float d = distToSegment2D({static_cast<float>(px) + 0.5f, static_cast<float>(py) + 0.5f}, a, b);
            if (d > thickness + 0.8f) continue;
            const float cov = saturate(thickness + 0.5f - d) * rgba.w;
            if (cov <= 0.01f) continue;
            const std::size_t idx = (static_cast<std::size_t>(py) * img.width + static_cast<std::size_t>(px)) * 4u;
            img.pixels[idx + 0u] = static_cast<std::uint8_t>(lerp(static_cast<float>(img.pixels[idx + 0u]), rgba.x * 255.0f, cov));
            img.pixels[idx + 1u] = static_cast<std::uint8_t>(lerp(static_cast<float>(img.pixels[idx + 1u]), rgba.y * 255.0f, cov));
            img.pixels[idx + 2u] = static_cast<std::uint8_t>(lerp(static_cast<float>(img.pixels[idx + 2u]), rgba.z * 255.0f, cov));
        }
    }
}

Vec3 axisUnitVector(GizmoAxis axis) noexcept {
    switch (axis) {
        case GizmoAxis::X: return {1.0f, 0.0f, 0.0f};
        case GizmoAxis::Y: return {0.0f, 1.0f, 0.0f};
        case GizmoAxis::Z: return {0.0f, 0.0f, 1.0f};
        default:           return {0.0f, 0.0f, 0.0f};
    }
}

void appendBoxToMesh(MeshData& m, Vec3 center, Vec3 halfExt, Quat rot, Vec3 color) {
    const std::uint32_t base = static_cast<std::uint32_t>(m.vertices.size());
    struct FaceDef { Vec3 n; Vec3 u; Vec3 v; };
    static constexpr FaceDef kFaces[6] = {
        {{ 0, 0, 1}, { 1, 0, 0}, {0, 1, 0}},
        {{ 0, 0,-1}, {-1, 0, 0}, {0, 1, 0}},
        {{ 1, 0, 0}, { 0, 0,-1}, {0, 1, 0}},
        {{-1, 0, 0}, { 0, 0, 1}, {0, 1, 0}},
        {{ 0, 1, 0}, { 1, 0, 0}, {0, 0,-1}},
        {{ 0,-1, 0}, { 1, 0, 0}, {0, 0, 1}},
    };
    const Mat4 rotM = quatToMat4(normalize(rot));
    for (int f = 0; f < 6; ++f) {
        const std::uint32_t fb = static_cast<std::uint32_t>(m.vertices.size());
        const Vec3 nw = normalize(transformDirection(rotM, kFaces[f].n));
        const Vec2 corners[4] = {{-1,-1}, {1,-1}, {1,1}, {-1,1}};
        for (int c = 0; c < 4; ++c) {
            const Vec3 local = {
                (kFaces[f].n.x + kFaces[f].u.x * corners[c].x + kFaces[f].v.x * corners[c].y) * halfExt.x,
                (kFaces[f].n.y + kFaces[f].u.y * corners[c].x + kFaces[f].v.y * corners[c].y) * halfExt.y,
                (kFaces[f].n.z + kFaces[f].u.z * corners[c].x + kFaces[f].v.z * corners[c].y) * halfExt.z};
            const Vec3 pw = center + transformDirection(rotM, local);
            Vertex v{};
            v.position[0] = pw.x; v.position[1] = pw.y; v.position[2] = pw.z;
            v.normal[0] = nw.x;   v.normal[1] = nw.y;   v.normal[2] = nw.z;
            v.color[0] = color.x; v.color[1] = color.y; v.color[2] = color.z; v.color[3] = 1.0f;
            m.vertices.push_back(v);
        }
        // CCW outward winding
        m.indices.push_back(fb + 0u); m.indices.push_back(fb + 1u); m.indices.push_back(fb + 2u);
        m.indices.push_back(fb + 0u); m.indices.push_back(fb + 2u); m.indices.push_back(fb + 3u);
    }
    (void)base;
}

void appendSphereToMesh(MeshData& m, Vec3 center, float radius, Vec3 color) {
    constexpr int kRings = 10;
    constexpr int kSectors = 16;
    const std::uint32_t base = static_cast<std::uint32_t>(m.vertices.size());
    for (int r = 0; r <= kRings; ++r) {
        const float v = static_cast<float>(r) / static_cast<float>(kRings);
        const float phi = v * std::numbers::pi_v<float>;
        for (int s = 0; s <= kSectors; ++s) {
            const float u = static_cast<float>(s) / static_cast<float>(kSectors);
            const float theta = u * 2.0f * std::numbers::pi_v<float>;
            const Vec3 n{std::sin(phi) * std::cos(theta), std::cos(phi), std::sin(phi) * std::sin(theta)};
            const Vec3 p = center + n * radius;
            Vertex vt{};
            vt.position[0] = p.x; vt.position[1] = p.y; vt.position[2] = p.z;
            vt.normal[0] = n.x;   vt.normal[1] = n.y;   vt.normal[2] = n.z;
            vt.color[0] = color.x; vt.color[1] = color.y; vt.color[2] = color.z; vt.color[3] = 1.0f;
            m.vertices.push_back(vt);
        }
    }
    const int stride = kSectors + 1;
    for (int r = 0; r < kRings; ++r) {
        for (int s = 0; s < kSectors; ++s) {
            const std::uint32_t i0 = base + static_cast<std::uint32_t>(r * stride + s);
            const std::uint32_t i1 = i0 + 1u;
            const std::uint32_t i2 = base + static_cast<std::uint32_t>((r + 1) * stride + s);
            const std::uint32_t i3 = i2 + 1u;
            m.indices.push_back(i0); m.indices.push_back(i2); m.indices.push_back(i1);
            m.indices.push_back(i1); m.indices.push_back(i2); m.indices.push_back(i3);
        }
    }
}

} // namespace

// ============================================================================
// ViewportTransformGizmo
// ============================================================================
GizmoAxis ViewportTransformGizmo::hitTestHandles(Vec2 mouseScreenPx, Vec2 viewportSizePx,
                                                 const Mat4& viewProj, Vec3 origin,
                                                 float thresholdPx) const noexcept {
    Vec2 o2d{};
    if (!projectPoint(viewProj, origin, viewportSizePx.x, viewportSizePx.y, o2d)) {
        return GizmoAxis::None;
    }

    GizmoAxis best = GizmoAxis::None;
    float bestDist = thresholdPx;
    for (GizmoAxis ax : {GizmoAxis::X, GizmoAxis::Y, GizmoAxis::Z}) {
        Vec2 tip2d{};
        if (!projectPoint(viewProj, origin + axisUnitVector(ax) * handleLengthMeters,
                          viewportSizePx.x, viewportSizePx.y, tip2d)) {
            continue;
        }
        const float d = distToSegment2D(mouseScreenPx, o2d, tip2d);
        if (d < bestDist) {
            bestDist = d;
            best = ax;
        }
    }
    return best;
}

void ViewportTransformGizmo::beginDrag(GizmoAxis axis, Vec2 mouseScreenPx, const TransformSnapshot& initial) noexcept {
    if (axis == GizmoAxis::None) return;
    activeAxis = axis;
    dragging_ = true;
    dragStartMouse_ = mouseScreenPx;
    dragStartTransform_ = initial;
}

TransformSnapshot ViewportTransformGizmo::updateDrag(Vec2 mouseScreenPx, Vec2 viewportSizePx,
                                                     const Mat4& viewProj) const noexcept {
    if (!dragging_ || activeAxis == GizmoAxis::None) return dragStartTransform_;

    TransformSnapshot next = dragStartTransform_;
    const Vec3 axisW = axisUnitVector(activeAxis);
    Vec2 o2d{}, tip2d{};
    if (!projectPoint(viewProj, dragStartTransform_.position, viewportSizePx.x, viewportSizePx.y, o2d) ||
        !projectPoint(viewProj, dragStartTransform_.position + axisW * handleLengthMeters,
                      viewportSizePx.x, viewportSizePx.y, tip2d)) {
        return next;
    }

    const Vec2 screenAxis = tip2d - o2d;
    const float screenLen = length(screenAxis);
    if (screenLen < 1.0f) return next;

    const Vec2 screenDir = screenAxis * (1.0f / screenLen);
    const Vec2 mouseDelta = mouseScreenPx - dragStartMouse_;
    // Convert screen-projected pixel drag along handle into exact world-space meter/radian delta!
    const float unitsAlongAxis = ((mouseDelta.x * screenDir.x + mouseDelta.y * screenDir.y) / screenLen) * handleLengthMeters;

    if (operation == GizmoOperation::Translate) {
        next.position = dragStartTransform_.position + axisW * unitsAlongAxis;
    } else if (operation == GizmoOperation::Rotate) {
        next.eulerRadians = dragStartTransform_.eulerRadians + axisW * (unitsAlongAxis * 2.4f);
    } else if (operation == GizmoOperation::Scale) {
        next.scale = {
            std::max(0.1f, dragStartTransform_.scale.x + axisW.x * unitsAlongAxis),
            std::max(0.1f, dragStartTransform_.scale.y + axisW.y * unitsAlongAxis),
            std::max(0.1f, dragStartTransform_.scale.z + axisW.z * unitsAlongAxis)};
    }
    return next;
}

void ViewportTransformGizmo::endDragAndCommit(const std::string& objectName,
                                              const TransformSnapshot& finalTransform,
                                              std::function<void(const TransformSnapshot&)> applyFn,
                                              UndoHistory& history) {
    if (!dragging_) return;
    const TransformSnapshot before = dragStartTransform_;
    const TransformSnapshot after = finalTransform;
    dragging_ = false;
    activeAxis = GizmoAxis::None;

    const float moved = length(after.position - before.position) +
                        length(after.eulerRadians - before.eulerRadians) +
                        length(after.scale - before.scale);
    if (moved > 1.0e-4f) {
        const char* opStr = (operation == GizmoOperation::Translate) ? "Translate "
                          : (operation == GizmoOperation::Rotate ? "Rotate " : "Scale ");
        history.record(EditorAction{
            std::string(opStr) + objectName,
            [applyFn, before]() { applyFn(before); },
            [applyFn, after]()  { applyFn(after);  }
        });
    }
}

void ViewportTransformGizmo::drawOntoImage(renderer::ImageRGBA8& img, const Mat4& viewProj, Vec3 origin) const {
    const float fw = static_cast<float>(img.width);
    const float fh = static_cast<float>(img.height);
    Vec2 o2d{};
    if (!projectPoint(viewProj, origin, fw, fh, o2d)) return;

    struct AxisVisual { GizmoAxis ax; Vec4 baseCol; };
    const AxisVisual axes[3] = {
        {GizmoAxis::X, {0.98f, 0.28f, 0.36f, 0.96f}},
        {GizmoAxis::Y, {0.26f, 0.94f, 0.48f, 0.96f}},
        {GizmoAxis::Z, {0.28f, 0.64f, 1.00f, 0.96f}},
    };

    for (const auto& av : axes) {
        const bool hi = (activeAxis == av.ax || hoveredAxis == av.ax);
        const Vec4 col = hi ? Vec4{1.0f, 0.88f, 0.24f, 1.0f} : av.baseCol;
        const Vec3 tipW = origin + axisUnitVector(av.ax) * handleLengthMeters;
        Vec2 tip2d{};
        if (!projectPoint(viewProj, tipW, fw, fh, tip2d)) continue;

        drawThickLine(img, o2d, tip2d, col, hi ? 3.2f : 2.4f);

        // Arrowhead wings in 2D screen space
        const Vec2 dir = tip2d - o2d;
        const float dLen = length(dir);
        if (dLen > 6.0f) {
            const Vec2 u = dir * (1.0f / dLen);
            const Vec2 perp{-u.y, u.x};
            drawThickLine(img, tip2d, tip2d - u * 11.0f + perp * 5.5f, col, 2.2f);
            drawThickLine(img, tip2d, tip2d - u * 11.0f - perp * 5.5f, col, 2.2f);
        }
    }
    // Center white pivot diamond
    drawThickLine(img, o2d - Vec2{4.0f, 0.0f}, o2d + Vec2{4.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 0.95f}, 3.0f);
}

// ============================================================================
// Procedural Vermilion Torii Gate & Jolt Dynamic Props Visual Meshes
// ============================================================================
MeshData buildVermilionToriiMesh() {
    MeshData m{};
    const Vec3 vermilion{0.88f, 0.19f, 0.22f};
    const Vec3 charcoal {0.14f, 0.12f, 0.18f};
    const Vec3 stoneBase{0.52f, 0.48f, 0.58f};

    // Pedestal bases + Left/Right vermilion pillars at z = -2.95m
    appendBoxToMesh(m, {-2.15f, 0.18f, -2.95f}, {0.26f, 0.18f, 0.26f}, Quat::identity(), stoneBase);
    appendBoxToMesh(m, { 2.15f, 0.18f, -2.95f}, {0.26f, 0.18f, 0.26f}, Quat::identity(), stoneBase);
    appendBoxToMesh(m, {-2.15f, 1.85f, -2.95f}, {0.15f, 1.65f, 0.15f}, Quat::identity(), vermilion);
    appendBoxToMesh(m, { 2.15f, 1.85f, -2.95f}, {0.15f, 1.65f, 0.15f}, Quat::identity(), vermilion);

    // Nuki tie-beam + Kasagi upper lintel + Shimagi black cap + Gakuzuka center plaque!
    appendBoxToMesh(m, {0.0f, 2.82f, -2.95f}, {2.55f, 0.10f, 0.12f}, Quat::identity(), vermilion);
    appendBoxToMesh(m, {0.0f, 3.42f, -2.95f}, {2.85f, 0.12f, 0.20f}, Quat::identity(), vermilion);
    appendBoxToMesh(m, {0.0f, 3.56f, -2.95f}, {2.95f, 0.06f, 0.22f}, Quat::identity(), charcoal);
    appendBoxToMesh(m, {0.0f, 3.12f, -2.95f}, {0.18f, 0.24f, 0.14f}, Quat::identity(), charcoal);
    return m;
}

MeshData buildJoltRigidBodiesVisualMesh(const JoltBodySnapshot* snapshots, std::size_t count) {
    MeshData m{};
    if (snapshots == nullptr) return m;
    for (std::size_t i = 0u; i < count; ++i) {
        const JoltBodySnapshot& b = snapshots[i];
        if (!b.isDynamic) continue;
        if (b.kind == JoltBodyShapeKind::Box) {
            appendBoxToMesh(m, b.position, b.halfExtentsOrParams, b.rotation, {0.82f, 0.56f, 0.34f});
        } else if (b.kind == JoltBodyShapeKind::Sphere) {
            appendSphereToMesh(m, b.position, b.halfExtentsOrParams.x, {0.42f, 0.88f, 1.00f});
        } else if (b.kind == JoltBodyShapeKind::Capsule) {
            appendBoxToMesh(m, b.position,
                            {b.halfExtentsOrParams.x, b.halfExtentsOrParams.y + b.halfExtentsOrParams.x, b.halfExtentsOrParams.x},
                            b.rotation, {0.92f, 0.44f, 0.68f});
        }
    }
    return m;
}

} // namespace sakura
