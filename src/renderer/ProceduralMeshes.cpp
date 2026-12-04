#include "sakura/renderer/ProceduralMeshes.hpp"

#include <algorithm>
#include <cmath>

namespace sakura::renderer {
namespace {

constexpr float kPi = 3.14159265358979323846f;

Vec3 rotateY(Vec3 v, float radians) noexcept {
    const float c = std::cos(radians);
    const float s = std::sin(radians);
    return {v.x * c + v.z * s, v.y, -v.x * s + v.z * c};
}

Vec3 positionOf(const Vertex& v) noexcept { return {v.position[0], v.position[1], v.position[2]}; }

struct Builder {
    MeshData mesh;

    std::size_t triangleCount() const noexcept { return mesh.indices.size() / 3u; }

    // Winding fix-up for one closed part: a triangle whose outward normal points at the part's own
    // centre is inside-out, so it is swapped. Lofts, boxes and wheels are all star-shaped about
    // their centre, which is what makes this exact rather than a guess.
    void orientPart(std::size_t firstTriangle, Vec3 centre) {
        for (std::size_t t = firstTriangle; t < triangleCount(); ++t) {
            const std::uint32_t ia = mesh.indices[t * 3u];
            const std::uint32_t ib = mesh.indices[t * 3u + 1u];
            const std::uint32_t ic = mesh.indices[t * 3u + 2u];
            const Vec3 a = positionOf(mesh.vertices[ia]);
            const Vec3 b = positionOf(mesh.vertices[ib]);
            const Vec3 c = positionOf(mesh.vertices[ic]);
            const Vec3 face = cross(b - a, c - a);
            const Vec3 centroid = (a + b + c) * (1.0f / 3.0f);
            if (dot(face, centroid - centre) < 0.0f) {
                mesh.indices[t * 3u + 1u] = ic;
                mesh.indices[t * 3u + 2u] = ib;
            }
        }
    }

    std::uint32_t addVertex(Vec3 position, Vec3 normal, Vec2 uv, Vec3 colour) {
        Vertex v{};
        v.position[0] = position.x;
        v.position[1] = position.y;
        v.position[2] = position.z;
        v.normal[0] = normal.x;
        v.normal[1] = normal.y;
        v.normal[2] = normal.z;
        v.uv[0] = uv.x;
        v.uv[1] = uv.y;
        v.color[0] = colour.x;
        v.color[1] = colour.y;
        v.color[2] = colour.z;
        v.color[3] = 1.0f;
        mesh.vertices.push_back(v);
        return static_cast<std::uint32_t>(mesh.vertices.size() - 1u);
    }

    void addTriangle(std::uint32_t a, std::uint32_t b, std::uint32_t c) {
        mesh.indices.push_back(a);
        mesh.indices.push_back(b);
        mesh.indices.push_back(c);
    }

    void addQuad(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
        addTriangle(a, b, c);
        addTriangle(a, c, d);
    }

    // Closed box: six quads, twelve triangles, flat normals. Used for the splitter, wing, supports
    // and the lamp clusters.
    void addBox(Vec3 centre, Vec3 half, Vec3 colour, float yaw = 0.0f) {
        const std::size_t first = triangleCount();
        Vec3 corners[8];
        for (int i = 0; i < 8; ++i) {
            const Vec3 local{(i & 1) ? half.x : -half.x, (i & 2) ? half.y : -half.y, (i & 4) ? half.z : -half.z};
            corners[i] = centre + rotateY(local, yaw);
        }
        const int faces[6][4] = {
            {1, 3, 7, 5}, // +x
            {0, 4, 6, 2}, // -x
            {2, 6, 7, 3}, // +y
            {0, 1, 5, 4}, // -y
            {4, 5, 7, 6}, // +z
            {0, 2, 3, 1}, // -z
        };
        const Vec3 faceNormals[6] = {
            rotateY(Vec3{1.0f, 0.0f, 0.0f}, yaw), rotateY(Vec3{-1.0f, 0.0f, 0.0f}, yaw),
            Vec3{0.0f, 1.0f, 0.0f}, Vec3{0.0f, -1.0f, 0.0f},
            rotateY(Vec3{0.0f, 0.0f, 1.0f}, yaw), rotateY(Vec3{0.0f, 0.0f, -1.0f}, yaw),
        };
        for (int f = 0; f < 6; ++f) {
            std::uint32_t v[4];
            for (int k = 0; k < 4; ++k) {
                v[k] = addVertex(corners[faces[f][k]], faceNormals[f], Vec2{static_cast<float>(k & 1), static_cast<float>((k >> 1) & 1)},
                                 colour);
            }
            addQuad(v[0], v[1], v[2], v[3]);
        }
        orientPart(first, centre);
    }

    // Wheel: a tyre barrel about the x axis, capped by a rim disc on the outer face. Closed.
    void addWheel(Vec3 centre, float radius, float halfWidth, int segments, Vec3 tyre, Vec3 rim) {
        const std::size_t first = triangleCount();
        std::vector<std::uint32_t> left;
        std::vector<std::uint32_t> right;
        left.reserve(static_cast<std::size_t>(segments));
        right.reserve(static_cast<std::size_t>(segments));
        for (int i = 0; i < segments; ++i) {
            const float angle = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(segments);
            const Vec3 radial{0.0f, std::cos(angle), std::sin(angle)};
            left.push_back(addVertex(centre + radial * radius + Vec3{-halfWidth, 0.0f, 0.0f}, radial,
                                     Vec2{0.0f, static_cast<float>(i) / static_cast<float>(segments)}, tyre));
            right.push_back(addVertex(centre + radial * radius + Vec3{halfWidth, 0.0f, 0.0f}, radial,
                                      Vec2{1.0f, static_cast<float>(i) / static_cast<float>(segments)}, tyre));
        }
        for (int i = 0; i < segments; ++i) {
            const int next = (i + 1) % segments;
            addQuad(left[static_cast<std::size_t>(i)], left[static_cast<std::size_t>(next)],
                    right[static_cast<std::size_t>(next)], right[static_cast<std::size_t>(i)]);
        }
        // Outer rim disc (a fan around a hub vertex) and the inner cover.
        const std::uint32_t outerHub = addVertex(centre + Vec3{halfWidth + 0.004f, 0.0f, 0.0f}, Vec3{1.0f, 0.0f, 0.0f}, Vec2{0.5f, 0.5f}, rim);
        const std::uint32_t innerHub = addVertex(centre + Vec3{-halfWidth - 0.004f, 0.0f, 0.0f}, Vec3{-1.0f, 0.0f, 0.0f}, Vec2{0.5f, 0.5f}, tyre);
        std::vector<std::uint32_t> outerRing;
        std::vector<std::uint32_t> innerRing;
        for (int i = 0; i < segments; ++i) {
            const float angle = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(segments);
            const Vec3 radial{0.0f, std::cos(angle), std::sin(angle)};
            outerRing.push_back(addVertex(centre + radial * (radius * 0.46f) + Vec3{halfWidth + 0.004f, 0.0f, 0.0f},
                                          Vec3{1.0f, 0.0f, 0.0f}, Vec2{0.5f, 0.5f}, rim));
            innerRing.push_back(addVertex(centre + radial * (radius * 0.46f) + Vec3{-halfWidth - 0.004f, 0.0f, 0.0f},
                                          Vec3{-1.0f, 0.0f, 0.0f}, Vec2{0.5f, 0.5f}, tyre));
        }
        for (int i = 0; i < segments; ++i) {
            const int next = (i + 1) % segments;
            addTriangle(outerHub, outerRing[static_cast<std::size_t>(next)], outerRing[static_cast<std::size_t>(i)]);
            addTriangle(innerHub, innerRing[static_cast<std::size_t>(i)], innerRing[static_cast<std::size_t>(next)]);
            (void)0;
            // Annulus between the rim disc and the tyre wall on both faces.
            addQuad(outerRing[static_cast<std::size_t>(i)], outerRing[static_cast<std::size_t>(next)],
                    right[static_cast<std::size_t>(next)], right[static_cast<std::size_t>(i)]);
            addQuad(innerRing[static_cast<std::size_t>(next)], innerRing[static_cast<std::size_t>(i)],
                    left[static_cast<std::size_t>(i)], left[static_cast<std::size_t>(next)]);
        }
        orientPart(first, centre);
    }

    // Lofts a closed shell through a list of rounded-rectangle cross-sections along +z.
    struct Section {
        float z;
        float halfWidth;
        float halfHeight;
        float centreY;
        float squircle;   // 2 = ellipse, 4 = rounded box
        float lowerScale; // squashes the underside so the body does not look like a sausage
    };

    void addLoft(const std::vector<Section>& sections, int ringSegments, Vec3 colour) {
        const std::size_t firstTriangle = triangleCount();
        std::vector<std::vector<std::uint32_t>> rings;
        rings.reserve(sections.size());
        for (const Section& s : sections) {
            std::vector<std::uint32_t> ring;
            ring.reserve(static_cast<std::size_t>(ringSegments));
            for (int i = 0; i < ringSegments; ++i) {
                const float angle = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(ringSegments);
                const float c = std::cos(angle);
                const float sn = std::sin(angle);
                const float exponent = 2.0f / std::max(s.squircle, 1.5f);
                const float px = std::copysign(std::pow(std::abs(c), exponent), c) * s.halfWidth;
                float py = std::copysign(std::pow(std::abs(sn), exponent), sn) * s.halfHeight;
                if (py < 0.0f) py *= s.lowerScale;
                ring.push_back(addVertex(Vec3{px, s.centreY + py, s.z}, Vec3{0.0f, 1.0f, 0.0f},
                                         Vec2{0.5f + 0.5f * c, 0.5f + 0.5f * sn}, colour));
            }
            rings.push_back(std::move(ring));
        }

        for (std::size_t s = 0; s + 1u < rings.size(); ++s) {
            for (int i = 0; i < ringSegments; ++i) {
                const int next = (i + 1) % ringSegments;
                addQuad(rings[s][static_cast<std::size_t>(i)], rings[s][static_cast<std::size_t>(next)],
                        rings[s + 1u][static_cast<std::size_t>(next)], rings[s + 1u][static_cast<std::size_t>(i)]);
            }
        }

        // Caps: a fan to a centre vertex at each end keeps the shell closed.
        const Section& first = sections.front();
        const std::uint32_t rearHub = addVertex(Vec3{0.0f, first.centreY, first.z}, Vec3{0.0f, 0.0f, -1.0f},
                                                Vec2{0.5f, 0.5f}, colour);
        for (int i = 0; i < ringSegments; ++i) {
            const int next = (i + 1) % ringSegments;
            addTriangle(rearHub, rings.front()[static_cast<std::size_t>(i)], rings.front()[static_cast<std::size_t>(next)]);
        }
        const Section& last = sections.back();
        const std::uint32_t frontHub = addVertex(Vec3{0.0f, last.centreY, last.z}, Vec3{0.0f, 0.0f, 1.0f},
                                                 Vec2{0.5f, 0.5f}, colour);
        for (int i = 0; i < ringSegments; ++i) {
            const int next = (i + 1) % ringSegments;
            addTriangle(frontHub, rings.back()[static_cast<std::size_t>(next)], rings.back()[static_cast<std::size_t>(i)]);
        }

        Vec3 centre{0.0f, 0.0f, 0.0f};
        for (const Section& s : sections) centre = centre + Vec3{0.0f, s.centreY, s.z};
        centre = centre * (1.0f / static_cast<float>(std::max<std::size_t>(sections.size(), 1u)));
        orientPart(firstTriangle, centre);
    }

    // Smooth normals from the accumulated face normals, then normalise.
    void finalise() {
        mesh.smoothNormals.assign(mesh.vertices.size(), Vec3{0.0f, 0.0f, 0.0f});
        for (std::size_t i = 0; i + 2u < mesh.indices.size(); i += 3u) {
            const std::uint32_t ia = mesh.indices[i];
            const std::uint32_t ib = mesh.indices[i + 1u];
            const std::uint32_t ic = mesh.indices[i + 2u];
            const Vec3 a = positionOf(mesh.vertices[ia]);
            const Vec3 b = positionOf(mesh.vertices[ib]);
            const Vec3 c = positionOf(mesh.vertices[ic]);
            const Vec3 face = cross(b - a, c - a);
            mesh.smoothNormals[ia] = mesh.smoothNormals[ia] + face;
            mesh.smoothNormals[ib] = mesh.smoothNormals[ib] + face;
            mesh.smoothNormals[ic] = mesh.smoothNormals[ic] + face;
        }
        for (std::size_t v = 0; v < mesh.vertices.size(); ++v) {
            const float lengthSq = dot(mesh.smoothNormals[v], mesh.smoothNormals[v]);
            const Vec3 n = lengthSq > 1.0e-12f ? mesh.smoothNormals[v] * (1.0f / std::sqrt(lengthSq))
                                               : Vec3{0.0f, 1.0f, 0.0f};
            mesh.vertices[v].normal[0] = n.x;
            mesh.vertices[v].normal[1] = n.y;
            mesh.vertices[v].normal[2] = n.z;
        }
    }
};

} // namespace

SportsCarSpec makeSportsCarSpec() noexcept {
    return SportsCarSpec{};
}

SportsCarParts makeSportsCar(const SportsCarSpec& spec) {
    SportsCarParts parts{};
    Builder builder;

    const Vec3 paint = spec.paintColour;
    const Vec3 trim{0.10f, 0.10f, 0.12f};      // dark plastic / underbody
    const Vec3 glass = spec.glassColour;
    const Vec3 accent = spec.accentColour;
    const Vec3 headlamp{1.0f, 0.97f, 0.86f};
    const Vec3 taillamp{1.0f, 0.14f, 0.18f};

    // ---- body: rear deck -> haunch -> cabin base -> nose ----
    const std::vector<Builder::Section> body{
        {-2.20f, 0.60f, 0.24f, 0.60f, 3.4f, 0.65f},
        {-1.90f, 0.84f, 0.34f, 0.58f, 3.6f, 0.60f},
        {-1.25f, 0.97f, 0.42f, 0.56f, 3.8f, 0.58f},
        {-0.40f, 0.95f, 0.40f, 0.54f, 3.9f, 0.58f},
        {0.45f, 0.94f, 0.38f, 0.52f, 3.9f, 0.58f},
        {1.30f, 0.88f, 0.32f, 0.50f, 3.7f, 0.60f},
        {1.92f, 0.70f, 0.22f, 0.46f, 3.4f, 0.66f},
        {2.20f, 0.52f, 0.14f, 0.42f, 3.2f, 0.70f},
    };
    builder.addLoft(body, 24, paint);
    parts.bodyTriangleCount = static_cast<std::uint32_t>(builder.mesh.indices.size() / 3u);

    // ---- greenhouse: the cabin sits on the body, darker, narrower ----
    const std::vector<Builder::Section> cabin{
        {-1.15f, 0.66f, 0.06f, 0.90f, 4.2f, 1.0f},
        {-0.70f, 0.68f, 0.17f, 0.92f, 4.4f, 1.0f},
        {-0.05f, 0.64f, 0.19f, 0.92f, 4.4f, 1.0f},
        {0.55f, 0.58f, 0.12f, 0.88f, 4.2f, 1.0f},
        {0.90f, 0.46f, 0.04f, 0.84f, 3.8f, 1.0f},
    };
    builder.addLoft(cabin, 20, glass);

    // ---- rear wing: blade plus two supports ----
    builder.addBox(Vec3{0.0f, 0.98f, -2.02f}, Vec3{0.78f, 0.022f, 0.16f}, trim);
    builder.addBox(Vec3{-0.55f, 0.84f, -2.00f}, Vec3{0.03f, 0.10f, 0.07f}, trim);
    builder.addBox(Vec3{0.55f, 0.84f, -2.00f}, Vec3{0.03f, 0.10f, 0.07f}, trim);

    // ---- front splitter + side sills ----
    builder.addBox(Vec3{0.0f, 0.16f, 2.02f}, Vec3{0.80f, 0.028f, 0.22f}, trim);
    builder.addBox(Vec3{0.0f, 0.14f, -0.30f}, Vec3{0.94f, 0.035f, 1.55f}, trim);

    // ---- lamps ----
    builder.addBox(Vec3{-0.50f, 0.50f, 2.14f}, Vec3{0.16f, 0.045f, 0.035f}, headlamp, 0.06f);
    builder.addBox(Vec3{0.50f, 0.50f, 2.14f}, Vec3{0.16f, 0.045f, 0.035f}, headlamp, -0.06f);
    builder.addBox(Vec3{-0.46f, 0.66f, -2.18f}, Vec3{0.20f, 0.035f, 0.03f}, taillamp);
    builder.addBox(Vec3{0.46f, 0.66f, -2.18f}, Vec3{0.20f, 0.035f, 0.03f}, taillamp);

    // ---- wheels ----
    const float radius = 0.34f;
    const float halfWidth = 0.13f;
    const float wheelbase = 2.65f;
    const float track = 1.62f;
    const Vec3 tyreColour{0.055f, 0.055f, 0.065f};
    const Vec3 wheelOffsets[4] = {
        {-track * 0.5f, radius, wheelbase * 0.5f},
        {track * 0.5f, radius, wheelbase * 0.5f},
        {-track * 0.5f, radius, -wheelbase * 0.5f},
        {track * 0.5f, radius, -wheelbase * 0.5f},
    };
    const std::uint32_t beforeWheels = static_cast<std::uint32_t>(builder.mesh.indices.size() / 3u);
    if (spec.withWheels) {
        for (int i = 0; i < 4; ++i) {
            builder.addWheel(wheelOffsets[i], radius, halfWidth, 20, tyreColour, accent);
            parts.wheelCentres[i] = wheelOffsets[i];
        }
    }
    parts.wheelTriangleCount = static_cast<std::uint32_t>(builder.mesh.indices.size() / 3u) - beforeWheels;
    parts.wheelRadius = radius;
    parts.wheelbase = wheelbase;
    parts.track = track;

    builder.mesh.name = "SportsCar";
    builder.finalise();

    // Place: yaw about the rear axle, then translate.
    const float yaw = spec.yawDegrees * (kPi / 180.0f);
    if (std::abs(yaw) > 1.0e-6f || spec.origin.x != 0.0f || spec.origin.y != 0.0f || spec.origin.z != 0.0f) {
        parts.mesh = transformMesh(builder.mesh, spec.yawDegrees, spec.origin);
        for (int i = 0; i < 4; ++i) {
            parts.wheelCentres[i] = rotateY(parts.wheelCentres[i], yaw) + spec.origin;
        }
    } else {
        parts.mesh = builder.mesh;
    }

    parts.length = 4.40f;
    parts.width = 1.95f;
    parts.height = 1.20f;
    return parts;
}

MeshData transformMesh(const MeshData& mesh, float yawDegrees, Vec3 translation) {
    MeshData out = mesh;
    const float yaw = yawDegrees * (kPi / 180.0f);
    for (Vertex& v : out.vertices) {
        const Vec3 position{v.position[0], v.position[1], v.position[2]};
        const Vec3 normal{v.normal[0], v.normal[1], v.normal[2]};
        const Vec3 rotatedPosition = rotateY(position, yaw) + translation;
        const Vec3 rotatedNormal = rotateY(normal, yaw);
        v.position[0] = rotatedPosition.x;
        v.position[1] = rotatedPosition.y;
        v.position[2] = rotatedPosition.z;
        v.normal[0] = rotatedNormal.x;
        v.normal[1] = rotatedNormal.y;
        v.normal[2] = rotatedNormal.z;
    }
    for (Vec3& n : out.smoothNormals) n = rotateY(n, yaw);
    return out;
}

} // namespace sakura::renderer
