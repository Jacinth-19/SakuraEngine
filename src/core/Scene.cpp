#include "sakura/core/Scene.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace sakura {

Mat4 Transform::matrix() const noexcept {
    return translation(position) * rotationZ(rotation.z) * rotationY(rotation.y) *
           rotationX(rotation.x) * scaling(scale);
}

MeshData makeUvSphere(std::uint32_t rings, std::uint32_t sectors) {
    rings = std::max(rings, 3u);
    sectors = std::max(sectors, 3u);

    MeshData mesh;
    mesh.name = "UV sphere";
    mesh.vertices.reserve(static_cast<std::size_t>(rings + 1) * (sectors + 1));
    mesh.indices.reserve(static_cast<std::size_t>(rings) * sectors * 6);

    constexpr float pi = std::numbers::pi_v<float>;
    for (std::uint32_t ring = 0; ring <= rings; ++ring) {
        const float v = static_cast<float>(ring) / static_cast<float>(rings);
        const float theta = v * pi;
        const float sinTheta = std::sin(theta);
        const float cosTheta = std::cos(theta);
        for (std::uint32_t sector = 0; sector <= sectors; ++sector) {
            const float u = static_cast<float>(sector) / static_cast<float>(sectors);
            const float phi = u * (2.0f * pi);
            const Vec3 normal{sinTheta * std::cos(phi), cosTheta, sinTheta * std::sin(phi)};

            Vertex vertex{};
            vertex.position[0] = normal.x;
            vertex.position[1] = normal.y;
            vertex.position[2] = normal.z;
            vertex.normal[0] = normal.x;
            vertex.normal[1] = normal.y;
            vertex.normal[2] = normal.z;
            vertex.uv[0] = u;
            vertex.uv[1] = v;
            vertex.color[0] = vertex.color[1] = vertex.color[2] = vertex.color[3] = 1.0f;
            vertex.weights[0] = 1.0f;
            mesh.vertices.push_back(vertex);
        }
    }

    const std::uint32_t stride = sectors + 1;
    for (std::uint32_t ring = 0; ring < rings; ++ring) {
        for (std::uint32_t sector = 0; sector < sectors; ++sector) {
            const std::uint32_t a = ring * stride + sector;
            const std::uint32_t b = a + stride;
            const std::uint32_t c = a + 1;
            const std::uint32_t d = b + 1;
            // Winding is outward for the parameterization above.
            mesh.indices.insert(mesh.indices.end(), {a, c, b, c, d, b});
        }
    }
    return mesh;
}

namespace {

MaterialDefinition material(std::string name, Vec4 base, Vec4 shade, Vec4 rim,
                            Vec4 emissive, Vec4 outline, float outlineWidth,
                            float roughness, float toony = 0.88f) {
    MaterialDefinition result;
    result.name = std::move(name);
    result.uniform.baseColorFactor = base;
    result.uniform.shadeColorFactor = {shade.x, shade.y, shade.z, toony};
    result.uniform.rimColorFactor = rim;
    result.uniform.emissiveFactor = emissive;
    result.uniform.outlineColorFactor = {outline.x, outline.y, outline.z, outlineWidth};
    // x rim lift, y rim lighting mix, z alpha cutoff, w GI equalization
    result.uniform.params0 = {0.025f, 0.20f, 0.50f, 0.32f};
    // x metallic, y roughness, z outline mode, w normal texture enabled
    result.uniform.params1 = {0.0f, roughness, 0.0f, 0.0f};
    // MToon, opaque, one-sided, no material matcap.
    result.uniform.flags = {1u, 0u, 0u, 0u};
    return result;
}

DrawInstance part(std::size_t materialIndex, Vec3 position, Vec3 scale,
                  Vec3 rotation = {}, float animationAmount = 0.0f,
                  bool outline = true) {
    DrawInstance result;
    result.mesh = 0;
    result.material = materialIndex;
    result.transform.position = position;
    result.transform.scale = scale;
    result.transform.rotation = rotation;
    result.animationAmount = animationAmount;
    result.drawOutline = outline;
    return result;
}

} // namespace

DemoScene makeDemoScene() {
    DemoScene scene;
    scene.meshes.push_back(makeUvSphere());

    scene.materials.push_back(material(
        "warm porcelain skin", {1.0f, 0.74f, 0.60f, 1.0f}, {0.74f, 0.48f, 0.40f, 1.0f},
        {0.78f, 0.56f, 0.80f, 2.2f}, {0.0f, 0.0f, 0.0f, 0.0f},
        {0.20f, 0.10f, 0.20f, 1.0f}, 0.010f, 0.62f));
    scene.materials.push_back(material(
        "midnight blue hair", {0.095f, 0.13f, 0.29f, 1.0f}, {0.045f, 0.055f, 0.16f, 1.0f},
        {0.36f, 0.60f, 1.0f, 2.8f}, {0.018f, 0.035f, 0.12f, 0.0f},
        {0.035f, 0.045f, 0.12f, 1.0f}, 0.012f, 0.24f));
    scene.materials.push_back(material(
        "sakura coat", {0.78f, 0.20f, 0.39f, 1.0f}, {0.36f, 0.08f, 0.20f, 1.0f},
        {1.0f, 0.48f, 0.74f, 2.5f}, {0.010f, 0.002f, 0.010f, 0.0f},
        {0.20f, 0.045f, 0.10f, 1.0f}, 0.012f, 0.48f));
    scene.materials.push_back(material(
        "moonlit ivory", {0.90f, 0.86f, 0.79f, 1.0f}, {0.58f, 0.63f, 0.75f, 1.0f},
        {0.75f, 0.84f, 1.0f, 2.3f}, {0.0f, 0.0f, 0.0f, 0.0f},
        {0.12f, 0.12f, 0.18f, 1.0f}, 0.008f, 0.55f));
    scene.materials.push_back(material(
        "eye whites", {0.97f, 0.93f, 0.88f, 1.0f}, {0.72f, 0.72f, 0.82f, 1.0f},
        {0.64f, 0.78f, 1.0f, 2.6f}, {0.0f, 0.0f, 0.0f, 0.0f},
        {0.075f, 0.055f, 0.11f, 1.0f}, 0.005f, 0.28f));
    scene.materials.push_back(material(
        "deep teal eyes", {0.045f, 0.40f, 0.54f, 1.0f}, {0.02f, 0.14f, 0.27f, 1.0f},
        {0.30f, 0.90f, 1.0f, 3.0f}, {0.015f, 0.09f, 0.13f, 0.0f},
        {0.025f, 0.08f, 0.11f, 1.0f}, 0.004f, 0.16f));
    scene.materials.push_back(material(
        "golden charms", {0.92f, 0.58f, 0.16f, 1.0f}, {0.48f, 0.25f, 0.055f, 1.0f},
        {1.0f, 0.74f, 0.30f, 2.2f}, {0.04f, 0.018f, 0.002f, 0.0f},
        {0.20f, 0.12f, 0.035f, 1.0f}, 0.006f, 0.22f));
    scene.materials.push_back(material(
        "indigo stockings", {0.13f, 0.18f, 0.34f, 1.0f}, {0.055f, 0.075f, 0.17f, 1.0f},
        {0.40f, 0.57f, 0.92f, 2.1f}, {0.0f, 0.0f, 0.0f, 0.0f},
        {0.035f, 0.045f, 0.09f, 1.0f}, 0.009f, 0.40f));

    // The built-in figure is assembled from reusable skinned-ready sphere meshes;
    // imported VRM meshes can use the exact same vertex and material contract.
    scene.instances.push_back(part(2, {0.0f, 1.25f, 0.0f}, {0.33f, 0.44f, 0.23f})); // jacket / torso
    scene.instances.push_back(part(3, {0.0f, 1.56f, 0.015f}, {0.17f, 0.14f, 0.17f})); // collar
    scene.instances.push_back(part(2, {0.0f, 0.93f, -0.005f}, {0.42f, 0.22f, 0.31f}, {0.0f, 0.0f, 0.0f})); // skirt
    scene.instances.push_back(part(3, {0.0f, 1.64f, 0.0f}, {0.105f, 0.14f, 0.105f})); // neck
    scene.instances.push_back(part(0, {0.0f, 1.94f, 0.015f}, {0.285f, 0.335f, 0.245f})); // face
    scene.instances.push_back(part(1, {0.0f, 2.04f, -0.070f}, {0.315f, 0.355f, 0.245f})); // crown
    scene.instances.push_back(part(1, {0.0f, 1.65f, -0.145f}, {0.255f, 0.47f, 0.19f})); // long back hair
    scene.instances.push_back(part(1, {-0.145f, 2.075f, 0.105f}, {0.16f, 0.21f, 0.145f}, {0.0f, 0.0f, -0.20f}));
    scene.instances.push_back(part(1, {0.0f, 2.12f, 0.13f}, {0.115f, 0.20f, 0.14f}, {0.0f, 0.0f, 0.05f}));
    scene.instances.push_back(part(1, {0.145f, 2.075f, 0.105f}, {0.16f, 0.21f, 0.145f}, {0.0f, 0.0f, 0.20f}));

    // Large readable anime eyes, with eye-white, iris, pupil and catchlight layers.
    for (float side : {-1.0f, 1.0f}) {
        scene.instances.push_back(part(4, {side * 0.105f, 1.947f, 0.239f}, {0.057f, 0.083f, 0.030f}));
        scene.instances.push_back(part(5, {side * 0.105f, 1.940f, 0.264f}, {0.031f, 0.050f, 0.018f}, {}, 0.0f, false));
        scene.instances.push_back(part(1, {side * 0.105f, 1.938f, 0.278f}, {0.013f, 0.030f, 0.010f}, {}, 0.0f, false));
        scene.instances.push_back(part(3, {side * 0.114f, 1.963f, 0.287f}, {0.010f, 0.015f, 0.007f}, {}, 0.0f, false));
        scene.instances.push_back(part(0, {side * 0.29f, 1.93f, 0.015f}, {0.065f, 0.09f, 0.06f})); // ears
    }

    // Arms and hands, with a restrained idle sway.
    scene.instances.push_back(part(2, {-0.37f, 1.30f, 0.0f}, {0.115f, 0.30f, 0.12f}, {0.0f, 0.0f, -0.26f}, 0.13f));
    scene.instances.push_back(part(2, {0.37f, 1.30f, 0.0f}, {0.115f, 0.30f, 0.12f}, {0.0f, 0.0f, 0.26f}, 0.13f));
    scene.instances.push_back(part(0, {-0.45f, 1.02f, 0.02f}, {0.105f, 0.11f, 0.105f}));
    scene.instances.push_back(part(0, {0.45f, 1.02f, 0.02f}, {0.105f, 0.11f, 0.105f}));

    // Stockings and polished shoes.
    scene.instances.push_back(part(7, {-0.15f, 0.48f, 0.0f}, {0.13f, 0.39f, 0.135f}));
    scene.instances.push_back(part(7, {0.15f, 0.48f, 0.0f}, {0.13f, 0.39f, 0.135f}));
    scene.instances.push_back(part(1, {-0.15f, 0.095f, 0.055f}, {0.16f, 0.105f, 0.23f}));
    scene.instances.push_back(part(1, {0.15f, 0.095f, 0.055f}, {0.16f, 0.105f, 0.23f}));

    // Small collar ribbons and a warm hair ornament catch the key light.
    scene.instances.push_back(part(2, {-0.19f, 1.53f, -0.22f}, {0.17f, 0.13f, 0.055f}));
    scene.instances.push_back(part(2, {0.19f, 1.53f, -0.22f}, {0.17f, 0.13f, 0.055f}));
    scene.instances.push_back(part(6, {0.205f, 2.19f, 0.045f}, {0.055f, 0.055f, 0.045f}));

    return scene;
}

} // namespace sakura
