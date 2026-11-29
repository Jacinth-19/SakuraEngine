#include "sakura/anime/WickedAnimeRig.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sakura::anime {

namespace {

void recomputeSmoothNormals(MeshData& mesh, float faceProxyBlend = 0.0f) {
    std::vector<Vec3> accum(mesh.vertices.size(), Vec3{0.0f, 0.0f, 0.0f});
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const auto i0 = mesh.indices[i];
        const auto i1 = mesh.indices[i + 1];
        const auto i2 = mesh.indices[i + 2];
        const Vec3 p0{mesh.vertices[i0].position[0], mesh.vertices[i0].position[1], mesh.vertices[i0].position[2]};
        const Vec3 p1{mesh.vertices[i1].position[0], mesh.vertices[i1].position[1], mesh.vertices[i1].position[2]};
        const Vec3 p2{mesh.vertices[i2].position[0], mesh.vertices[i2].position[1], mesh.vertices[i2].position[2]};
        const Vec3 fn = cross(p1 - p0, p2 - p0);
        accum[i0] += fn;
        accum[i1] += fn;
        accum[i2] += fn;
    }
    for (std::size_t v = 0; v < mesh.vertices.size(); ++v) {
        Vec3 n = normalize(accum[v]);
        if (length(n) < 1.0e-5f) n = {0.0f, 1.0f, 0.0f};
        if (faceProxyBlend > 0.0f) {
            const Vec3 p{mesh.vertices[v].position[0], mesh.vertices[v].position[1], mesh.vertices[v].position[2]};
            // Guilty Gear / VRM anime face proxy normal: spherize front-facing facial normals
            // around a slightly offset forward center so cel terminators sweep cleanly across cheeks.
            if (p.z > 0.05f) {
                const Vec3 proxy = normalize(p - Vec3{0.0f, 0.08f, -0.22f});
                const float mask = smoothstep(0.05f, 0.55f, p.z) * faceProxyBlend;
                n = normalize(mix(n, proxy, mask));
            }
        }
        mesh.vertices[v].normal[0] = n.x;
        mesh.vertices[v].normal[1] = n.y;
        mesh.vertices[v].normal[2] = n.z;
    }
}

MaterialDefinition makeAnimeMaterial(std::string name, Vec4 base, Vec4 shade, Vec4 rim,
                                     Vec4 emissive, Vec4 outline, float outlineWidth,
                                     float roughness, WickedShaderType shaderType,
                                     float toony = 0.90f, bool doubleSided = false) {
    MaterialDefinition result;
    result.name = std::move(name);
    result.uniform.baseColorFactor = base;
    result.uniform.shadeColorFactor = {shade.x, shade.y, shade.z, toony};
    result.uniform.rimColorFactor = rim;
    result.uniform.emissiveFactor = emissive;
    result.uniform.outlineColorFactor = {outline.x, outline.y, outline.z, outlineWidth};
    result.uniform.params0 = {0.03f, 0.22f, 0.50f, 0.34f};
    result.uniform.params1 = {0.0f, roughness, 0.0f, 0.0f};
    unsigned int zFlags = doubleSided ? 1u : 0u;
    if (shaderType == WickedShaderType::ClothSheen) {
        zFlags |= 2u; // Charlie cloth sheen bit
    }
    unsigned int xFlag = 1u; // MToon
    if (shaderType == WickedShaderType::WickedCartoon || shaderType == WickedShaderType::ClothSheen ||
        shaderType == WickedShaderType::AnisotropicHair) {
        xFlag = 2u; // Wicked 2-stage SSS Cartoon + MToon hybrid
    } else if (shaderType == WickedShaderType::PBR) {
        xFlag = 0u;
    }
    unsigned int wFlag = (shaderType == WickedShaderType::ClearcoatEye) ? 1u : 0u;
    result.uniform.flags = {xFlag, 0u, zFlags, wFlag};
    return result;
}

} // namespace

MeshData makeSculptedAnimeHeadMesh(std::uint32_t rings, std::uint32_t sectors) {
    rings = std::max(rings, 8u);
    sectors = std::max(sectors, 12u);

    MeshData mesh;
    mesh.name = "Sculpted Anime Head";
    constexpr float pi = std::numbers::pi_v<float>;

    for (std::uint32_t ring = 0; ring <= rings; ++ring) {
        const float v = static_cast<float>(ring) / static_cast<float>(rings);
        const float theta = v * pi;
        const float sinT = std::sin(theta);
        const float cosT = std::cos(theta);

        for (std::uint32_t sector = 0; sector <= sectors; ++sector) {
            const float u = static_cast<float>(sector) / static_cast<float>(sectors);
            const float phi = u * (2.0f * pi);
            float x = sinT * std::cos(phi);
            float y = cosT;
            float z = sinT * std::sin(phi);

            // Sculpt classic anime V-jawline & soft cheek contour on lower hemisphere (y < 0.15)
            const float lower = saturate((0.18f - y) / 1.18f);
            const float front = saturate(z);
            const float jawNarrowX = 1.0f - 0.34f * lower * lower;
            const float jawTaperZ = 1.0f - 0.16f * lower * lower;
            x *= jawNarrowX;
            z *= jawTaperZ;

            // Gentle forward chin point and cheek fullness
            const float cheek = std::exp(-std::pow((y + 0.18f) * 3.8f, 2.0f)) * front;
            x *= (1.0f + 0.06f * cheek);
            z += 0.065f * front * (1.0f - 0.45f * lower);

            // Delicate anime nose tip around y = -0.14, x = 0, z > 0.85
            const float noseMask = std::exp(-std::pow(x * 7.5f, 2.0f) - std::pow((y + 0.14f) * 6.5f, 2.0f)) *
                                   smoothstep(0.65f, 0.98f, z);
            z += 0.075f * noseMask;

            Vertex vert{};
            vert.position[0] = x;
            vert.position[1] = y;
            vert.position[2] = z;
            vert.uv[0] = u;
            vert.uv[1] = v;
            vert.color[0] = vert.color[1] = vert.color[2] = vert.color[3] = 1.0f;
            vert.weights[0] = 1.0f;
            mesh.vertices.push_back(vert);
        }
    }

    const std::uint32_t stride = sectors + 1;
    for (std::uint32_t ring = 0; ring < rings; ++ring) {
        for (std::uint32_t sector = 0; sector < sectors; ++sector) {
            const std::uint32_t a = ring * stride + sector;
            const std::uint32_t b = a + stride;
            const std::uint32_t c = a + 1;
            const std::uint32_t d = b + 1;
            mesh.indices.insert(mesh.indices.end(), {a, c, b, c, d, b});
        }
    }
    recomputeSmoothNormals(mesh, 0.68f);
    return mesh;
}

MeshData makeTaperedHairStrandMesh(std::uint32_t lengthSegments, std::uint32_t radialSegments, float curveBend) {
    lengthSegments = std::max(lengthSegments, 6u);
    radialSegments = std::max(radialSegments, 6u);

    MeshData mesh;
    mesh.name = "Anime Hair Lock";
    constexpr float pi = std::numbers::pi_v<float>;

    // Parameterized along local Y from 0.0 (root) down to -1.0 (pointed tip) so it aligns with SpringBone axes!
    for (std::uint32_t ring = 0; ring <= lengthSegments; ++ring) {
        const float v = static_cast<float>(ring) / static_cast<float>(lengthSegments);
        // Fullness bulge near upper-middle, tapering to a sharp anime strand tip at v = 1
        const float profile = std::sin(std::min(v * 0.92f + 0.08f, 1.0f) * pi) * (1.0f - v * 0.68f) +
                              (1.0f - v) * 0.24f;
        const float radius = std::max(0.015f, profile);
        const float y = -v;
        const float sweepZ = curveBend * (v * v * 0.85f - std::sin(v * pi) * 0.22f);

        for (std::uint32_t sector = 0; sector <= radialSegments; ++sector) {
            const float u = static_cast<float>(sector) / static_cast<float>(radialSegments);
            const float phi = u * (2.0f * pi);
            // Flattened anime ribbon-lock cross section with subtle center ridge
            const float ridge = 1.0f + 0.14f * std::cos(phi * 3.0f);
            const float x = std::cos(phi) * radius * ridge;
            const float z = std::sin(phi) * radius * 0.62f * ridge + sweepZ;

            Vertex vert{};
            vert.position[0] = x;
            vert.position[1] = y;
            vert.position[2] = z;
            vert.uv[0] = u;
            vert.uv[1] = v;
            vert.color[0] = vert.color[1] = vert.color[2] = vert.color[3] = 1.0f;
            vert.weights[0] = 1.0f;
            mesh.vertices.push_back(vert);
        }
    }

    const std::uint32_t stride = radialSegments + 1;
    for (std::uint32_t ring = 0; ring < lengthSegments; ++ring) {
        for (std::uint32_t sector = 0; sector < radialSegments; ++sector) {
            const std::uint32_t a = ring * stride + sector;
            const std::uint32_t b = a + stride;
            const std::uint32_t c = a + 1;
            const std::uint32_t d = b + 1;
            mesh.indices.insert(mesh.indices.end(), {a, c, b, c, d, b});
        }
    }
    recomputeSmoothNormals(mesh, 0.0f);
    return mesh;
}

MeshData makePleatedSkirtMesh(std::uint32_t rings, std::uint32_t sectors, std::uint32_t pleats) {
    rings = std::max(rings, 6u);
    sectors = std::max(sectors, 24u);

    MeshData mesh;
    mesh.name = "Anime Pleated Skirt";
    constexpr float pi = std::numbers::pi_v<float>;

    for (std::uint32_t ring = 0; ring <= rings; ++ring) {
        const float v = static_cast<float>(ring) / static_cast<float>(rings);
        // Top waist at y = +0.5, flared hem at y = -0.5
        const float y = 0.5f - v;
        const float baseRadius = lerp(0.54f, 1.04f, std::pow(v, 0.86f));
        const float pleatDepth = 0.055f * smoothstep(0.08f, 0.95f, v);

        for (std::uint32_t sector = 0; sector <= sectors; ++sector) {
            const float u = static_cast<float>(sector) / static_cast<float>(sectors);
            const float phi = u * (2.0f * pi);
            // Crisp box-pleat harmonic (fundamental + 3rd harmonic)
            const float pAngle = phi * static_cast<float>(pleats);
            const float pleatWave = 0.82f * std::cos(pAngle) + 0.18f * std::cos(pAngle * 3.0f);
            const float r = baseRadius + pleatDepth * pleatWave;

            Vertex vert{};
            vert.position[0] = r * std::cos(phi);
            vert.position[1] = y;
            vert.position[2] = r * std::sin(phi);
            vert.uv[0] = u;
            vert.uv[1] = v;
            // Subtle white hem stripe near the bottom edge via vertex color brightness
            const float hemBand = (v > 0.86f && v < 0.93f) ? 1.28f : 1.0f;
            vert.color[0] = hemBand;
            vert.color[1] = hemBand;
            vert.color[2] = hemBand;
            vert.color[3] = 1.0f;
            vert.weights[0] = 1.0f;
            mesh.vertices.push_back(vert);
        }
    }

    const std::uint32_t stride = sectors + 1;
    for (std::uint32_t ring = 0; ring < rings; ++ring) {
        for (std::uint32_t sector = 0; sector < sectors; ++sector) {
            const std::uint32_t a = ring * stride + sector;
            const std::uint32_t b = a + stride;
            const std::uint32_t c = a + 1;
            const std::uint32_t d = b + 1;
            mesh.indices.insert(mesh.indices.end(), {a, c, b, c, d, b});
        }
    }
    recomputeSmoothNormals(mesh, 0.0f);
    return mesh;
}

MeshData makeTaperedLimbMesh(std::uint32_t rings, std::uint32_t sectors,
                             float topRadius, float bottomRadius) {
    rings = std::max(rings, 6u);
    sectors = std::max(sectors, 12u);

    MeshData mesh;
    mesh.name = "Sculpted Tapered Limb";
    constexpr float pi = std::numbers::pi_v<float>;

    for (std::uint32_t ring = 0; ring <= rings; ++ring) {
        const float v = static_cast<float>(ring) / static_cast<float>(rings);
        const float y = 1.0f - 2.0f * v;
        // Rounded endcaps + smooth anatomical taper
        const float cap = std::sqrt(std::max(0.0f, 1.0f - std::pow(clamp(y, -1.0f, 1.0f), 8.0f)));
        const float r = lerp(topRadius, bottomRadius, v) * cap;

        for (std::uint32_t sector = 0; sector <= sectors; ++sector) {
            const float u = static_cast<float>(sector) / static_cast<float>(sectors);
            const float phi = u * (2.0f * pi);

            Vertex vert{};
            vert.position[0] = r * std::cos(phi);
            vert.position[1] = y;
            vert.position[2] = r * std::sin(phi);
            vert.uv[0] = u;
            vert.uv[1] = v;
            vert.color[0] = vert.color[1] = vert.color[2] = vert.color[3] = 1.0f;
            vert.weights[0] = 1.0f;
            mesh.vertices.push_back(vert);
        }
    }

    const std::uint32_t stride = sectors + 1;
    for (std::uint32_t ring = 0; ring < rings; ++ring) {
        for (std::uint32_t sector = 0; sector < sectors; ++sector) {
            const std::uint32_t a = ring * stride + sector;
            const std::uint32_t b = a + stride;
            const std::uint32_t c = a + 1;
            const std::uint32_t d = b + 1;
            mesh.indices.insert(mesh.indices.end(), {a, c, b, c, d, b});
        }
    }
    recomputeSmoothNormals(mesh, 0.0f);
    return mesh;
}

WickedAnimeRig WickedAnimeRig::createShowcase() {
    WickedAnimeRig rig;
    rig.expressions = ExpressionComponent::makeDefaultVrmSet();
    rig.expressions.setPresetWeight(ExpressionPreset::Happy, 0.65f);

    // Meshes:
    // 0: UV Sphere (smooth gems, iris, joints)
    // 1: Sculpted Anime Head (V-chin + spherized face normals)
    // 2: Tapered Hair Strand (root at y=0, pointed tip at y=-1)
    // 3: Pleated Anime Skirt
    // 4: Tapered Anatomical Limb / Pillar
    // 5: Dynamic Wicked Ribbon Trail (rebuilt per frame)
    rig.scene.meshes.push_back(makeUvSphere(28, 36));
    rig.scene.meshes.push_back(makeSculptedAnimeHeadMesh(36, 44));
    rig.scene.meshes.push_back(makeTaperedHairStrandMesh(20, 14, 0.14f));
    rig.scene.meshes.push_back(makePleatedSkirtMesh(20, 72, 16));
    rig.scene.meshes.push_back(makeTaperedLimbMesh(18, 28, 1.0f, 0.76f));
    rig.trailMeshIndex = rig.scene.meshes.size();
    rig.scene.meshes.push_back(MeshData{"Wicked Ribbon Trail", {}, {}});

    // Materials customized through Wicked Engine's VRM_ToonMaterialCustomize rules:
    // 0: Skin (Wicked 2-Stage SSS Cartoon)
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Porcelain Skin", {1.0f, 0.80f, 0.70f, 1.0f}, {0.86f, 0.54f, 0.49f, 1.0f},
        {0.92f, 0.68f, 0.84f, 2.6f}, {0.0f, 0.0f, 0.0f, 0.06f},
        {0.24f, 0.11f, 0.16f, 1.0f}, 0.0085f, 0.64f, WickedShaderType::WickedCartoon, 0.90f));
    // 1: Midnight Indigo-Violet Hair (Anisotropic Angel-Ring + Toon)
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Twilight Indigo Hair", {0.11f, 0.14f, 0.34f, 1.0f}, {0.045f, 0.055f, 0.17f, 1.0f},
        {0.48f, 0.72f, 1.0f, 2.7f}, {0.025f, 0.045f, 0.15f, 0.02f},
        {0.03f, 0.035f, 0.11f, 1.0f}, 0.0095f, 0.22f, WickedShaderType::AnisotropicHair, 0.92f));
    // 2: Sakura Haori Coat & Ribbons (Charlie Cloth Sheen)
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Sakura Crimson Coat", {0.86f, 0.22f, 0.43f, 1.0f}, {0.42f, 0.09f, 0.23f, 1.0f},
        {1.0f, 0.56f, 0.80f, 2.4f}, {0.02f, 0.004f, 0.015f, 0.02f},
        {0.20f, 0.04f, 0.10f, 1.0f}, 0.0095f, 0.42f, WickedShaderType::ClothSheen, 0.89f, true));
    // 3: Ivory Sailor Blouse (Cloth Sheen)
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Moonlit Ivory Cloth", {0.95f, 0.92f, 0.89f, 1.0f}, {0.64f, 0.68f, 0.82f, 1.0f},
        {0.82f, 0.90f, 1.0f, 2.4f}, {0.0f, 0.0f, 0.0f, 0.03f},
        {0.14f, 0.13f, 0.20f, 1.0f}, 0.0075f, 0.48f, WickedShaderType::ClothSheen, 0.88f));
    // 4: Eye Sclera
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Anime Eye Sclera", {0.99f, 0.97f, 0.96f, 1.0f}, {0.78f, 0.80f, 0.90f, 1.0f},
        {0.70f, 0.84f, 1.0f, 3.0f}, {0.04f, 0.04f, 0.05f, 0.10f},
        {0.08f, 0.05f, 0.11f, 1.0f}, 0.003f, 0.18f, WickedShaderType::ClearcoatEye, 0.94f));
    // 5: Luminous Teal-Cyan Anime Iris
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Celestial Cyan Eye Iris", {0.08f, 0.62f, 0.82f, 1.0f}, {0.04f, 0.20f, 0.44f, 1.0f},
        {0.45f, 0.96f, 1.0f, 2.5f}, {0.06f, 0.30f, 0.44f, 0.12f},
        {0.02f, 0.08f, 0.14f, 1.0f}, 0.002f, 0.12f, WickedShaderType::ClearcoatEye, 0.95f));
    // 6: Gold Kanzashi & Katana Tsuba
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Kanzashi Gold", {0.96f, 0.72f, 0.24f, 1.0f}, {0.54f, 0.30f, 0.07f, 1.0f},
        {1.0f, 0.86f, 0.44f, 2.0f}, {0.09f, 0.05f, 0.01f, 0.04f},
        {0.22f, 0.12f, 0.03f, 1.0f}, 0.0055f, 0.18f, WickedShaderType::MToon, 0.92f));
    // 7: Pleated Indigo Skirt & Thigh-Highs (Cloth Sheen)
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Indigo Pleated Skirt", {0.14f, 0.18f, 0.37f, 1.0f}, {0.06f, 0.075f, 0.19f, 1.0f},
        {0.46f, 0.64f, 0.98f, 2.2f}, {0.0f, 0.0f, 0.0f, 0.02f},
        {0.035f, 0.04f, 0.10f, 1.0f}, 0.0085f, 0.38f, WickedShaderType::ClothSheen, 0.90f, true));
    // 8: Face Eyelash / Brow / Pupil Dark Ink (matte deep ink so lashes stay velvety crisp)
    rig.scene.materials.push_back(makeAnimeMaterial(
        "FaceEyeline Ink", {0.06f, 0.045f, 0.10f, 1.0f}, {0.03f, 0.025f, 0.06f, 1.0f},
        {0.12f, 0.14f, 0.25f, 4.0f}, {0.0f, 0.0f, 0.0f, 0.0f},
        {0.02f, 0.015f, 0.04f, 1.0f}, 0.0f, 0.96f, WickedShaderType::WickedCartoon, 0.96f));
    // 9: Pure Starlight Eye Catchlight & Spirit Blade Core
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Eye Catchlight Star", {1.0f, 0.98f, 1.0f, 1.0f}, {0.95f, 0.92f, 1.0f, 1.0f},
        {1.0f, 0.90f, 1.0f, 2.0f}, {0.85f, 0.78f, 0.95f, 0.25f},
        {0.0f, 0.0f, 0.0f, 1.0f}, 0.0f, 0.10f, WickedShaderType::MToon, 0.98f));
    // 10: Warm Coral Anime Mouth / Inner Lip
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Coral Lip", {0.92f, 0.36f, 0.45f, 1.0f}, {0.64f, 0.18f, 0.27f, 1.0f},
        {1.0f, 0.62f, 0.70f, 2.5f}, {0.04f, 0.01f, 0.02f, 0.08f},
        {0.26f, 0.07f, 0.11f, 1.0f}, 0.0f, 0.35f, WickedShaderType::WickedCartoon, 0.92f));
    // 11: Shrine Vermilion Torii Lacquer
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Shrine Vermilion", {0.82f, 0.19f, 0.16f, 1.0f}, {0.40f, 0.07f, 0.09f, 1.0f},
        {1.0f, 0.52f, 0.38f, 2.4f}, {0.02f, 0.004f, 0.002f, 0.0f},
        {0.16f, 0.03f, 0.03f, 1.0f}, 0.012f, 0.34f, WickedShaderType::WickedCartoon, 0.88f));
    // 12: Dark Stone / Ebony Wood Trim
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Obsidian Shrine Stone", {0.15f, 0.16f, 0.22f, 1.0f}, {0.06f, 0.07f, 0.11f, 1.0f},
        {0.42f, 0.54f, 0.78f, 2.5f}, {0.0f, 0.0f, 0.0f, 0.0f},
        {0.04f, 0.04f, 0.07f, 1.0f}, 0.010f, 0.45f, WickedShaderType::WickedCartoon, 0.86f));
    // 13: Luminous Sakura Spirit Blade & Wicked Ribbon Trail
    rig.trailMaterialIndex = rig.scene.materials.size();
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Sakura Spirit Slash", {1.0f, 0.62f, 0.86f, 0.92f}, {0.82f, 0.32f, 0.74f, 1.0f},
        {1.0f, 0.85f, 0.98f, 1.8f}, {0.95f, 0.42f, 0.72f, 0.20f},
        {0.0f, 0.0f, 0.0f, 1.0f}, 0.0f, 0.14f, WickedShaderType::MToon, 0.95f, true));

    auto addPart = [&](std::size_t meshIdx, std::size_t matIdx, Vec3 pos, Vec3 scale,
                       Vec3 rot = {}, bool followsChar = true, bool outline = true, float anim = 0.0f) -> int {
        DrawInstance inst{};
        inst.mesh = meshIdx;
        inst.material = matIdx;
        inst.transform.position = pos;
        inst.transform.scale = scale;
        inst.transform.rotation = rot;
        inst.followsCharacter = followsChar;
        inst.drawOutline = outline;
        inst.castsShadow = true;
        inst.animationAmount = anim;
        customizeVrmToonMaterial(rig.scene.materials[matIdx].name, rig.scene.materials[matIdx], inst.castsShadow);
        const int idx = static_cast<int>(rig.scene.instances.size());
        rig.scene.instances.push_back(inst);
        return idx;
    };

    // --- Body, Sailor Blouse, Pleated Skirt, Haori Jacket & Bow ---
    addPart(4, 3, {0.0f, 1.35f, 0.0f}, {0.205f, 0.26f, 0.145f});                     // fitted blouse torso
    addPart(4, 2, {-0.14f, 1.31f, -0.02f}, {0.135f, 0.27f, 0.155f}, {0.0f, 0.0f, 0.08f}); // haori left lapel
    addPart(4, 2, { 0.14f, 1.31f, -0.02f}, {0.135f, 0.27f, 0.155f}, {0.0f, 0.0f, -0.08f}); // haori right lapel
    addPart(0, 7, {0.0f, 1.54f, 0.01f}, {0.21f, 0.085f, 0.16f});                     // sailor collar
    addPart(0, 2, {0.0f, 1.47f, 0.155f}, {0.055f, 0.048f, 0.038f});                  // chest bow knot
    addPart(2, 2, {-0.03f, 1.48f, 0.155f}, {0.075f, 0.22f, 0.04f}, {0.0f, 0.0f, -0.52f}); // bow left wing
    addPart(2, 2, { 0.03f, 1.48f, 0.155f}, {0.075f, 0.22f, 0.04f}, {0.0f, 0.0f,  0.52f}); // bow right wing
    addPart(3, 7, {0.0f, 0.99f, 0.0f}, {0.355f, 0.34f, 0.285f});                     // 16-pleat sailor skirt!
    addPart(0, 2, {0.0f, 1.15f, 0.0f}, {0.215f, 0.045f, 0.165f});                    // crimson obi waist sash
    addPart(4, 0, {0.0f, 1.65f, 0.005f}, {0.068f, 0.10f, 0.068f});                   // slender neck

    // --- Head & Expressive Face (driven by Humanoid LookAt + ExpressionComponent) ---
    rig.headInstance = addPart(1, 0, {0.0f, 1.93f, 0.02f}, {0.245f, 0.275f, 0.235f});
    rig.humanoid.boneInstances[static_cast<std::size_t>(HumanoidBone::Head)] = rig.headInstance;

    // Ears
    addPart(0, 0, {-0.235f, 1.91f, 0.005f}, {0.048f, 0.072f, 0.040f}, {0.0f, 0.0f, -0.18f});
    addPart(0, 0, { 0.235f, 1.91f, 0.005f}, {0.048f, 0.072f, 0.040f}, {0.0f, 0.0f,  0.18f});

    // Sculpted Hair Crown + Swept Fringe Bangs (parented to head in buildDrawCalls!)
    addPart(0, 1, {0.0f, 2.005f, -0.020f}, {0.272f, 0.285f, 0.268f}); // lush cranium hair cap
    // 7 layered anime fringe bangs sweeping cleanly in front of forehead & brows
    const std::array<float, 7> bangX{-0.185f, -0.125f, -0.062f, 0.004f, 0.066f, 0.128f, 0.188f};
    const std::array<float, 7> bangLen{0.28f, 0.235f, 0.215f, 0.235f, 0.210f, 0.235f, 0.28f};
    const std::array<float, 7> bangTilt{-0.24f, -0.13f, -0.05f, 0.03f, 0.07f, 0.14f, 0.25f};
    for (std::size_t b = 0; b < bangX.size(); ++b) {
        addPart(2, 1,
                {bangX[b], 2.175f, 0.218f - std::abs(bangX[b]) * 0.28f},
                {0.058f, bangLen[b], 0.050f},
                {-0.24f, 0.0f, bangTilt[b]});
    }
    // Cute top Ahoge cowlick + Golden Sakura Hair Kanzashi ornaments
    addPart(2, 1, {0.02f, 2.25f, 0.04f}, {0.036f, 0.18f, 0.030f}, {0.22f, 0.0f, 2.52f});
    addPart(0, 6, {-0.235f, 2.09f, -0.01f}, {0.046f, 0.046f, 0.042f});
    addPart(0, 2, {-0.255f, 2.11f, -0.01f}, {0.062f, 0.035f, 0.035f}, {0.0f, 0.0f, -0.35f});
    addPart(0, 6, { 0.235f, 2.09f, -0.01f}, {0.046f, 0.046f, 0.042f});
    addPart(0, 2, { 0.255f, 2.11f, -0.01f}, {0.062f, 0.035f, 0.035f}, {0.0f, 0.0f,  0.35f});

    // Large Expressive Anime Eyes + Lashes + Brows + Mouth (proudly on the sculpted face surface z ~ 0.252)
    for (int sideIdx = 0; sideIdx < 2; ++sideIdx) {
        const float side = (sideIdx == 0) ? -1.0f : 1.0f;
        // Sclera
        addPart(0, 4, {side * 0.090f, 1.922f, 0.246f}, {0.052f, 0.060f, 0.024f}, {0.0f, side * 0.16f, 0.0f}, true, false);
        // Large Luminous Cyan Iris
        const int iris = addPart(0, 5, {side * 0.090f, 1.919f, 0.256f}, {0.037f, 0.049f, 0.020f}, {0.0f, side * 0.16f, 0.0f}, true, false);
        // Deep Ink Pupil
        const int pupil = addPart(0, 8, {side * 0.090f, 1.916f, 0.266f}, {0.018f, 0.026f, 0.014f}, {0.0f, side * 0.16f, 0.0f}, true, false);
        // Primary upper-outer starlight catchlight & secondary lower gem catchlight
        const int hiA = addPart(0, 9, {side * 0.102f, 1.940f, 0.278f}, {0.012f, 0.014f, 0.008f}, {}, true, false);
        const int hiB = addPart(0, 9, {side * 0.077f, 1.898f, 0.276f}, {0.0065f, 0.0065f, 0.006f}, {}, true, false);
        // Thick sculpted upper anime eyelash arch
        const int lash = addPart(0, 8, {side * 0.092f, 1.968f, 0.262f}, {0.058f, 0.013f, 0.022f}, {0.0f, side * 0.16f, side * -0.10f}, true, false);
        // Expressive eyebrow
        const int brow = addPart(0, 8, {side * 0.094f, 2.012f, 0.256f}, {0.048f, 0.0075f, 0.018f}, {0.0f, side * 0.14f, side * 0.06f}, true, false);

        if (sideIdx == 0) {
            rig.leftIrisInstance = iris;
            rig.leftPupilInstance = pupil;
            rig.leftHighlightAInstance = hiA;
            rig.leftHighlightBInstance = hiB;
            rig.leftUpperLashInstance = lash;
            rig.leftBrowInstance = brow;
            rig.humanoid.boneInstances[static_cast<std::size_t>(HumanoidBone::LeftEye)] = iris;
        } else {
            rig.rightIrisInstance = iris;
            rig.rightPupilInstance = pupil;
            rig.rightHighlightAInstance = hiA;
            rig.rightHighlightBInstance = hiB;
            rig.rightUpperLashInstance = lash;
            rig.rightBrowInstance = brow;
            rig.humanoid.boneInstances[static_cast<std::size_t>(HumanoidBone::RightEye)] = iris;
        }
    }
    rig.mouthInstance = addPart(0, 10, {0.0f, 1.822f, 0.252f}, {0.026f, 0.012f, 0.016f}, {}, true, false);

    // --- Arms, Hands & Sakura Spirit Katana ---
    const int leftArm = addPart(4, 2, {-0.29f, 1.35f, 0.02f}, {0.088f, 0.24f, 0.092f}, {0.10f, 0.0f, -0.34f}, true, true, 0.06f);
    const int rightArm = addPart(4, 2, { 0.31f, 1.38f, 0.08f}, {0.088f, 0.24f, 0.092f}, {-0.38f, 0.0f,  0.46f}, true, true, 0.06f);
    rig.humanoid.boneInstances[static_cast<std::size_t>(HumanoidBone::LeftUpperArm)] = leftArm;
    rig.humanoid.boneInstances[static_cast<std::size_t>(HumanoidBone::RightUpperArm)] = rightArm;

    addPart(0, 0, {-0.40f, 1.12f, 0.06f}, {0.058f, 0.065f, 0.058f}); // left hand
    addPart(0, 0, { 0.46f, 1.24f, 0.22f}, {0.058f, 0.065f, 0.058f}); // right hand gripping spirit katana

    // Spirit Katana hilt, golden tsuba guard & luminous sakura blade
    addPart(4, 12, {0.42f, 1.18f, 0.16f}, {0.020f, 0.11f, 0.020f}, {0.48f, 0.22f, -0.68f});
    addPart(0, 6,  {0.49f, 1.27f, 0.25f}, {0.052f, 0.014f, 0.052f}, {0.48f, 0.22f, -0.68f});
    rig.bladeInstance = addPart(2, 13, {0.50f, 1.28f, 0.26f}, {0.026f, 0.92f, 0.012f}, {-2.66f, 0.22f, 2.46f}, true, false);

    // --- Legs, Zettai Ryouiki Skin Gap, Indigo Thigh-High Stockings & Polished Boots ---
    for (float side : {-1.0f, 1.0f}) {
        addPart(4, 0, {side * 0.135f, 0.72f, 0.0f}, {0.086f, 0.14f, 0.088f});  // upper thigh skin
        addPart(4, 7, {side * 0.138f, 0.39f, 0.0f}, {0.080f, 0.27f, 0.082f});  // indigo thigh-high stocking
        addPart(0, 12, {side * 0.140f, 0.085f, 0.045f}, {0.095f, 0.085f, 0.165f}); // polished school loafer/boot
        addPart(0, 6, {side * 0.140f, 0.125f, 0.145f}, {0.028f, 0.016f, 0.018f});  // gold buckle
    }

    // --- Wicked SpringBone Colliders (Head Sphere, Torso Capsule, Skirt/Hip Sphere) ---
    rig.springs.colliders.push_back({"Head Sphere", ColliderShape::Sphere, {0.0f, 1.94f, -0.01f}, {}, 0.27f, 0});
    rig.springs.colliders.push_back({"Torso Capsule", ColliderShape::Capsule, {0.0f, 1.54f, 0.0f}, {0.0f, 1.12f, 0.0f}, 0.23f, -1});
    rig.springs.colliders.push_back({"Skirt Flare Sphere", ColliderShape::Sphere, {0.0f, 0.96f, -0.02f}, {}, 0.36f, -1});
    rig.springs.colliders.push_back({"Stage Floor Plane", ColliderShape::Plane, {0.0f, 0.02f, 0.0f}, {0.0f, 1.0f, 0.0f}, 2.0f, -1});

    // --- Wicked Multi-Segment SpringBone Twin-Tails, Cheek Hime-Locks & Back Haori Ribbons ---
    auto addSpringChain = [&](const std::string& baseName, std::size_t matIdx, Vec3 headLocalAnchor,
                              Vec3 restDir, int links, float segLen, float radius,
                              float stiffness, float drag, float windAmt, bool attachToHead) {
        int prevSpring = attachToHead ? -2 : -1;
        for (int k = 0; k < links; ++k) {
            const float t = static_cast<float>(k) / static_cast<float>(std::max(links, 1));
            const float segScaleR = radius * (1.0f - t * 0.36f);
            const int instIdx = addPart(2, matIdx, headLocalAnchor, {segScaleR, segLen * 1.12f, segScaleR * 0.78f});
            SpringNode node{};
            node.name = baseName + "_" + std::to_string(k);
            node.drawInstanceIndex = instIdx;
            node.parentSpringIndex = prevSpring;
            node.localAnchor = headLocalAnchor;
            node.restBoneAxis = normalize(restDir);
            node.boneLength = segLen;
            node.stiffnessForce = stiffness * (1.0f - t * 0.22f);
            node.dragForce = drag;
            node.windForce = windAmt * (0.75f + t * 0.55f);
            node.gravityPower = 0.24f;
            node.hitRadius = segScaleR * 0.85f;
            prevSpring = static_cast<int>(rig.springs.nodes.size());
            rig.springs.nodes.push_back(node);
        }
    };

    // Left & Right 3-segment flowing Twin-Tails anchored to head!
    addSpringChain("TwinTail_L", 1, {-0.25f, 2.07f, -0.04f}, {-0.38f, -0.88f, -0.24f}, 3, 0.34f, 0.092f, 0.36f, 0.22f, 0.62f, true);
    addSpringChain("TwinTail_R", 1, { 0.25f, 2.07f, -0.04f}, { 0.38f, -0.88f, -0.24f}, 3, 0.34f, 0.092f, 0.36f, 0.22f, 0.62f, true);
    // Left & Right framing Cheek Side-Locks
    addSpringChain("SideLock_L", 1, {-0.21f, 1.98f, 0.11f}, {-0.10f, -0.98f, 0.12f}, 2, 0.20f, 0.048f, 0.48f, 0.28f, 0.42f, true);
    addSpringChain("SideLock_R", 1, { 0.21f, 1.98f, 0.11f}, { 0.10f, -0.98f, 0.12f}, 2, 0.20f, 0.048f, 0.48f, 0.28f, 0.42f, true);
    // Crimson Collar Back Ribbons fluttering in the sakura breeze
    addSpringChain("Ribbon_L", 2, {-0.12f, 1.50f, -0.15f}, {-0.26f, -0.85f, -0.45f}, 2, 0.28f, 0.058f, 0.28f, 0.20f, 0.78f, false);
    addSpringChain("Ribbon_R", 2, { 0.12f, 1.50f, -0.15f}, { 0.26f, -0.85f, -0.45f}, 2, 0.28f, 0.058f, 0.28f, 0.20f, 0.78f, false);

    // --- Two-Bone Foot IK Setup ---
    rig.leftFootIK.name = "LeftLegIK";
    rig.leftFootIK.rootPos = {-0.135f, 0.86f, 0.0f};
    rig.leftFootIK.targetPos = {-0.140f, 0.085f, 0.045f};
    rig.leftFootIK.solve();

    rig.rightFootIK.name = "RightLegIK";
    rig.rightFootIK.rootPos = {0.135f, 0.86f, 0.0f};
    rig.rightFootIK.targetPos = {0.140f, 0.085f, 0.045f};
    rig.rightFootIK.solve();

    // --- Background Anime Shrine Stage (Majestic Vermilion Torii Arch & Stone Lantern Bases) ---
    addPart(4, 11, {-2.25f, 1.85f, -2.95f}, {0.115f, 1.85f, 0.115f}, {0.0f, 0.0f, -0.03f}, false, true); // Left Torii pillar
    addPart(4, 11, { 2.25f, 1.85f, -2.95f}, {0.115f, 1.85f, 0.115f}, {0.0f, 0.0f,  0.03f}, false, true); // Right Torii pillar
    addPart(4, 12, {-2.25f, 0.15f, -2.95f}, {0.17f, 0.15f, 0.17f}, {}, false, true);                     // Left stone base
    addPart(4, 12, { 2.25f, 0.15f, -2.95f}, {0.17f, 0.15f, 0.17f}, {}, false, true);                     // Right stone base
    addPart(4, 11, { 0.0f,  3.68f, -2.95f}, {0.105f, 2.90f, 0.13f}, {0.0f, 0.0f, 1.5708f}, false, true); // Upper Kasagi beam
    addPart(4, 12, { 0.0f,  3.78f, -2.95f}, {0.065f, 2.98f, 0.15f}, {0.0f, 0.0f, 1.5708f}, false, true); // Ebony Shimagi cap
    addPart(4, 11, { 0.0f,  3.08f, -2.95f}, {0.076f, 2.48f, 0.09f}, {0.0f, 0.0f, 1.5708f}, false, true); // Lower Nuki beam
    addPart(4, 12, { 0.0f,  3.38f, -2.89f}, {0.12f, 0.22f, 0.045f}, {}, false, true);                    // Ebony Gaku plaque

    // Pre-warm SpringBones & RibbonTrail so frame 0 already has graceful natural drape!
    rig.springs.resetAll(Mat4::identity(), Mat4::identity());
    for (int step = 0; step < 36; ++step) {
        rig.stepSimulation(1.0f / 60.0f, static_cast<float>(step) * (1.0f / 60.0f), {0.0f, 1.75f, 4.5f});
    }
    return rig;
}

void WickedAnimeRig::applyConfig(const WickedEditorConfig& newConfig) {
    config = newConfig;
    // Reset primary emotions then set active emotion
    const std::array<ExpressionPreset, 6> emotions{
        ExpressionPreset::Happy, ExpressionPreset::Angry, ExpressionPreset::Sad,
        ExpressionPreset::Relaxed, ExpressionPreset::Surprised, ExpressionPreset::Neutral};
    for (ExpressionPreset p : emotions) {
        expressions.setPresetWeight(p, 0.0f, false);
    }
    if (config.activeEmotion != ExpressionPreset::Neutral) {
        expressions.setPresetWeight(config.activeEmotion, config.emotionWeight, config.binaryExpression);
    }
    expressions.forceTalking = config.forceTalking;
    expressions.blinkFrequency = config.blinkFrequency;

    humanoid.lookAtEnabled = config.lookAtEnabled;
    humanoid.lookAtTarget = config.lookAtTarget;
    humanoid.headSize = config.headScale;
    humanoid.armSpacing = config.armSpacing;
    humanoid.capsuleShadowEnabled = config.capsuleShadowsEnabled;

    for (SpringNode& n : springs.nodes) {
        n.disabled = !config.springsEnabled;
    }
}

void WickedAnimeRig::stepSimulation(float dtSeconds, float elapsedSeconds, Vec3 cameraPosition) {
    const float idleYaw = std::sin(elapsedSeconds * 0.55f) * 0.11f;
    const float breathY = std::sin(elapsedSeconds * 1.85f) * 0.012f;
    const Quat rootRot = quatFromAxisAngle({0.0f, 1.0f, 0.0f}, idleYaw);
    lastRootMatrix = translation({0.0f, breathY, 0.0f}) * quatToMat4(rootRot);

    headWorldPosition = transformPoint(lastRootMatrix, {0.0f, 1.93f, 0.02f});
    expressions.update(dtSeconds);
    humanoid.updateLookAt(headWorldPosition, rootRot, dtSeconds);

    const Vec3 neckPivot{0.0f, 1.72f, 0.01f};
    lastHeadMatrix = lastRootMatrix * translation(neckPivot) *
                     quatToMat4(humanoid.headDeltaRotation) *
                     scaling({humanoid.headSize, humanoid.headSize, humanoid.headSize}) *
                     translation(-neckPivot);

    // Temporarily scale wind/gravity according to Editor multipliers
    const WeatherWind baseWind = springs.wind;
    springs.wind.speed = baseWind.speed;
    const float windScale = config.springWindMultiplier;
    for (SpringNode& node : springs.nodes) {
        node.disabled = !config.springsEnabled;
    }
    springs.wind.direction = normalize(baseWind.direction) * std::max(windScale, 0.001f);
    if (windScale <= 0.001f) {
        springs.wind.direction = {0.0f, 0.0f, 0.0f};
    }
    springs.step(dtSeconds, elapsedSeconds, lastRootMatrix, lastHeadMatrix);
    springs.wind = baseWind;

    leftFootIK.solve();
    rightFootIK.solve();

    // Update luminous Wicked RibbonTrail sweeping around the character's spirit blade!
    bladeTrail.clear();
    if (config.ribbonTrailsEnabled) {
        constexpr int kArcPoints = 14;
        for (int i = 0; i < kArcPoints; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kArcPoints - 1);
            const float angle = elapsedSeconds * 1.6f - u * 2.45f;
            const float radius = 0.92f + 0.24f * std::sin(u * 3.14159f + elapsedSeconds * 0.9f);
            const Vec3 localPt{
                std::cos(angle) * radius + 0.16f,
                1.18f + std::sin(angle * 0.85f) * 0.44f + u * 0.26f,
                std::sin(angle) * radius * 0.72f + 0.18f};
            const Vec4 ptCol = mix(Vec4{1.0f, 0.88f, 0.52f, 0.95f}, Vec4{1.0f, 0.36f, 0.78f, 0.85f}, u);
            bladeTrail.addPoint(transformPoint(lastRootMatrix, localPt), 0.16f * (1.0f - u * 0.45f), ptCol);
        }
        scene.meshes[trailMeshIndex] = bladeTrail.buildCameraFacingMesh(cameraPosition);
    } else {
        scene.meshes[trailMeshIndex].vertices.clear();
        scene.meshes[trailMeshIndex].indices.clear();
    }
}

std::vector<ComputedDrawCall> WickedAnimeRig::buildDrawCalls(float elapsedSeconds) const {
    std::vector<ComputedDrawCall> calls;
    calls.reserve(scene.instances.size() + 1);

    const EvaluatedFacialPose face = expressions.evaluatePose();

    // Map spring draw-instance indices for O(1) lookup
    std::vector<int> instanceToSpring(scene.instances.size(), -1);
    for (std::size_t s = 0; s < springs.nodes.size(); ++s) {
        const int di = springs.nodes[s].drawInstanceIndex;
        if (di >= 0 && static_cast<std::size_t>(di) < instanceToSpring.size()) {
            instanceToSpring[static_cast<std::size_t>(di)] = static_cast<int>(s);
        }
    }

    for (std::size_t i = 0; i < scene.instances.size(); ++i) {
        const DrawInstance& inst = scene.instances[i];
        const int idx = static_cast<int>(i);
        ComputedDrawCall call{};
        call.meshIndex = inst.mesh;
        call.materialIndex = inst.material;
        call.castsShadow = inst.castsShadow;
        call.drawOutline = inst.drawOutline;
        call.isCharacter = inst.followsCharacter;

        // 1. SpringBone-driven hair / ribbon segment: orient directly from worldRoot -> currentTail!
        if (instanceToSpring[i] >= 0) {
            const SpringNode& sn = springs.nodes[static_cast<std::size_t>(instanceToSpring[i])];
            const Vec3 segVec = sn.currentTail - sn.worldRoot;
            const Vec3 dir = length(segVec) > 1.0e-5f ? normalize(segVec) : Vec3{0.0f, -1.0f, 0.0f};
            // Mesh local axis is -Y (0, -1, 0) from root (0,0,0) to tip (0,-1,0)
            const Quat rot = quatFromToRotation({0.0f, -1.0f, 0.0f}, dir);
            call.worldMatrix = translation(sn.worldRoot) * quatToMat4(rot) * scaling(inst.transform.scale);
            calls.push_back(call);
            continue;
        }

        Transform local = inst.transform;
        if (inst.animationAmount > 0.0f) {
            local.rotation.z += std::sin(elapsedSeconds * 2.1f + static_cast<float>(i) * 0.4f) * inst.animationAmount;
        }

        // Humanoid arm spacing from Wicked's HumanoidComponent
        if (idx == humanoid.boneInstances[static_cast<std::size_t>(HumanoidBone::LeftUpperArm)]) {
            local.rotation.z -= humanoid.armSpacing * 0.785f;
        } else if (idx == humanoid.boneInstances[static_cast<std::size_t>(HumanoidBone::RightUpperArm)]) {
            local.rotation.z += humanoid.armSpacing * 0.785f;
        }

        // Facial expression deformations (Blink, Happy, Angry, Sad, Surprised, Lip-Sync Mouth & LookAt Eyes!)
        const Vec2 eyeShift{
            clamp(face.lookHorizontal * 0.014f, -0.016f, 0.016f),
            clamp(face.lookVertical * 0.011f, -0.014f, 0.014f)};

        const bool isHeadChild = (inst.followsCharacter && inst.transform.position.y >= 1.78f);

        if (idx == leftIrisInstance || idx == rightIrisInstance ||
            idx == leftPupilInstance || idx == rightPupilInstance ||
            idx == leftHighlightAInstance || idx == rightHighlightAInstance ||
            idx == leftHighlightBInstance || idx == rightHighlightBInstance) {
            const bool isLeft = (idx == leftIrisInstance || idx == leftPupilInstance ||
                                 idx == leftHighlightAInstance || idx == leftHighlightBInstance);
            const float blink = isLeft ? face.blinkLeft : face.blinkRight;
            const Quat& eyeDelta = isLeft ? humanoid.leftEyeDeltaRotation : humanoid.rightEyeDeltaRotation;
            // Shift iris/pupil with both Humanoid LookAt quaternion and Expression Look presets
            const Vec3 lookOffset = rotateVec3(eyeDelta, {0.0f, 0.0f, 0.03f}) - Vec3{0.0f, 0.0f, 0.03f};
            local.position.x += lookOffset.x + eyeShift.x;
            local.position.y += lookOffset.y + eyeShift.y;
            const float surpriseShrink = (idx == leftPupilInstance || idx == rightPupilInstance)
                                             ? (1.0f - 0.28f * face.surprised)
                                             : 1.0f;
            local.scale.y *= std::max(0.06f, 1.0f - blink * 0.92f) * surpriseShrink;
            local.scale.x *= surpriseShrink;
        } else if (idx == leftUpperLashInstance || idx == rightUpperLashInstance) {
            const bool isLeft = (idx == leftUpperLashInstance);
            const float side = isLeft ? -1.0f : 1.0f;
            const float blink = isLeft ? face.blinkLeft : face.blinkRight;
            local.position.y -= blink * 0.052f - face.surprised * 0.014f;
            local.rotation.z += side * (face.happy * 0.18f - face.angry * 0.22f + face.sad * 0.18f);
        } else if (idx == leftBrowInstance || idx == rightBrowInstance) {
            const bool isLeft = (idx == leftBrowInstance);
            const float side = isLeft ? -1.0f : 1.0f;
            local.position.y += face.surprised * 0.022f + face.happy * 0.008f - face.angry * 0.015f;
            // Angry tilts brows inward-down; Sad tilts brows inward-up
            local.rotation.z += side * (-face.angry * 0.36f + face.sad * 0.32f + face.happy * 0.08f);
        } else if (idx == mouthInstance) {
            local.scale.x *= (1.0f + 0.55f * face.mouthWide - 0.28f * face.mouthRound);
            local.scale.y *= (0.45f + 1.85f * face.mouthOpen);
            local.position.y -= face.mouthOpen * 0.010f;
        }

        const Mat4 localMat = local.matrix();
        if (!inst.followsCharacter) {
            call.worldMatrix = localMat;
        } else if (isHeadChild) {
            call.worldMatrix = lastHeadMatrix * localMat;
        } else {
            call.worldMatrix = lastRootMatrix * localMat;
        }
        calls.push_back(call);
    }

    // Append Wicked RibbonTrail draw call if active
    if (config.ribbonTrailsEnabled && !scene.meshes[trailMeshIndex].indices.empty()) {
        ComputedDrawCall trailCall{};
        trailCall.meshIndex = trailMeshIndex;
        trailCall.materialIndex = trailMaterialIndex;
        trailCall.worldMatrix = Mat4::identity();
        trailCall.castsShadow = false;
        trailCall.drawOutline = false;
        trailCall.isCharacter = false;
        trailCall.isAdditiveTrail = true;
        calls.push_back(trailCall);
    }

    return calls;
}

std::vector<CapsuleOccluder> WickedAnimeRig::buildCapsuleOccluders() const {
    std::vector<CapsuleOccluder> out;
    if (!humanoid.capsuleShadowEnabled || !config.capsuleShadowsEnabled) return out;
    out.push_back({transformPoint(lastRootMatrix, {0.0f, 1.02f, 0.0f}),
                   transformPoint(lastRootMatrix, {0.0f, 1.62f, 0.0f}), 0.24f});
    out.push_back({transformPoint(lastHeadMatrix, {0.0f, 1.86f, 0.01f}),
                   transformPoint(lastHeadMatrix, {0.0f, 2.02f, 0.01f}), 0.23f});
    out.push_back({transformPoint(lastRootMatrix, {-0.14f, 0.08f, 0.03f}),
                   transformPoint(lastRootMatrix, {-0.135f, 0.88f, 0.0f}), 0.11f});
    out.push_back({transformPoint(lastRootMatrix, { 0.14f, 0.08f, 0.03f}),
                   transformPoint(lastRootMatrix, { 0.135f, 0.88f, 0.0f}), 0.11f});
    return out;
}

} // namespace sakura::anime
