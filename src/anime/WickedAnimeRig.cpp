#include "sakura/anime/WickedAnimeRig.hpp"

#include <algorithm>
#include <cmath>
#include <mutex>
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
    bakeSmoothOutlineNormalsAndMasks(mesh.vertices, mesh.indices, mesh.smoothNormals, mesh.outlineMasks, nullptr);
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
        zFlags |= 2u;
    }
    unsigned int xFlag = 1u;
    if (shaderType == WickedShaderType::WickedCartoon || shaderType == WickedShaderType::ClothSheen ||
        shaderType == WickedShaderType::AnisotropicHair) {
        xFlag = 2u;
    } else if (shaderType == WickedShaderType::PBR) {
        xFlag = 0u;
    }
    unsigned int wFlag = (shaderType == WickedShaderType::ClearcoatEye) ? 1u : 0u;
    result.uniform.flags = {xFlag, 0u, zFlags, wFlag};
    return result;
}

const VrmCharacterAsset& getCachedPrototypeVrm() {
    static std::once_flag s_once;
    static VrmCharacterAsset s_proto;
    std::call_once(s_once, []() {
        s_proto.loadFromFile(VrmCharacterAsset::resolveDefaultVrmPath());
    });
    return s_proto;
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
            const float lower = saturate((0.18f - y) / 1.18f);
            const float front = saturate(z);
            x *= (1.0f - 0.34f * lower * lower);
            z *= (1.0f - 0.16f * lower * lower);
            z += 0.065f * front * (1.0f - 0.45f * lower);
            Vertex vert{};
            vert.position[0] = x; vert.position[1] = y; vert.position[2] = z;
            vert.uv[0] = u; vert.uv[1] = v;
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
    for (std::uint32_t ring = 0; ring <= lengthSegments; ++ring) {
        const float v = static_cast<float>(ring) / static_cast<float>(lengthSegments);
        const float profile = std::sin(std::min(v * 0.92f + 0.08f, 1.0f) * pi) * (1.0f - v * 0.68f) + (1.0f - v) * 0.24f;
        const float radius = std::max(0.015f, profile);
        const float y = -v;
        const float sweepZ = curveBend * (v * v * 0.85f - std::sin(v * pi) * 0.22f);
        for (std::uint32_t sector = 0; sector <= radialSegments; ++sector) {
            const float u = static_cast<float>(sector) / static_cast<float>(radialSegments);
            const float phi = u * (2.0f * pi);
            const float ridge = 1.0f + 0.14f * std::cos(phi * 3.0f);
            Vertex vert{};
            vert.position[0] = std::cos(phi) * radius * ridge;
            vert.position[1] = y;
            vert.position[2] = std::sin(phi) * radius * 0.62f * ridge + sweepZ;
            vert.uv[0] = u; vert.uv[1] = v;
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
        const float y = 0.5f - v;
        const float baseRadius = lerp(0.54f, 1.04f, std::pow(v, 0.86f));
        const float pleatDepth = 0.055f * smoothstep(0.08f, 0.95f, v);
        for (std::uint32_t sector = 0; sector <= sectors; ++sector) {
            const float u = static_cast<float>(sector) / static_cast<float>(sectors);
            const float phi = u * (2.0f * pi);
            const float pAngle = phi * static_cast<float>(pleats);
            const float r = baseRadius + pleatDepth * (0.82f * std::cos(pAngle) + 0.18f * std::cos(pAngle * 3.0f));
            Vertex vert{};
            vert.position[0] = r * std::cos(phi);
            vert.position[1] = y;
            vert.position[2] = r * std::sin(phi);
            vert.uv[0] = u; vert.uv[1] = v;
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
        const float cap = std::sqrt(std::max(0.0f, 1.0f - std::pow(clamp(y, -1.0f, 1.0f), 8.0f)));
        const float r = lerp(topRadius, bottomRadius, v) * cap;
        for (std::uint32_t sector = 0; sector <= sectors; ++sector) {
            const float u = static_cast<float>(sector) / static_cast<float>(sectors);
            const float phi = u * (2.0f * pi);
            Vertex vert{};
            vert.position[0] = r * std::cos(phi);
            vert.position[1] = y;
            vert.position[2] = r * std::sin(phi);
            vert.uv[0] = u; vert.uv[1] = v;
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

// Feature #5 Showcase Mesh: Hard-edged 4-bevel diamond cross-section Japanese Katana blade!
// Split vertices have crisp hard bevel normals for specular flashes, while `smoothNormals` welds seams
// so inverted-hull outlines never crack open along the sharp blade edge or kissaki point!
MeshData makeHardEdgedKatanaBladeMesh(float bladeLen, float bladeWidth, float bladeThick) {
    MeshData mesh;
    mesh.name = "HardEdged_SakuraKatanaBlade";
    constexpr int kSegs = 14;

    auto emitQuadHard = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 d, float v0, float v1) {
        const Vec3 fn = normalize(cross(b - a, c - a));
        const std::uint32_t base = static_cast<std::uint32_t>(mesh.vertices.size());
        const Vec3 pts[4]{a, b, c, d};
        const Vec2 uvs[4]{{0.0f, v0}, {1.0f, v0}, {1.0f, v1}, {0.0f, v1}};
        for (int k = 0; k < 4; ++k) {
            Vertex vt{};
            vt.position[0] = pts[k].x; vt.position[1] = pts[k].y; vt.position[2] = pts[k].z;
            vt.normal[0] = fn.x; vt.normal[1] = fn.y; vt.normal[2] = fn.z;
            vt.uv[0] = uvs[k].x; vt.uv[1] = uvs[k].y;
            vt.color[0] = 1.0f; vt.color[1] = 0.0006f; vt.color[2] = 0.0f; vt.color[3] = 1.0f;
            vt.weights[0] = 1.0f;
            mesh.vertices.push_back(vt);
        }
        mesh.indices.insert(mesh.indices.end(), {base + 0u, base + 1u, base + 2u, base + 0u, base + 2u, base + 3u});
    };

    auto ringCrossSection = [&](float t) -> std::array<Vec3, 4> {
        const float y = t * bladeLen;
        const float curveZ = 0.042f * t * t; // Classic sori katana curvature
        const float taper = (t > 0.84f) ? std::max(0.002f, 1.0f - (t - 0.84f) / 0.16f) : 1.0f;
        const float w = bladeWidth * taper;
        const float th = bladeThick * taper;
        // 4 diamond ridge vertices: sharp cutting edge (+Z), back mune (-Z), left shinogi (-X), right shinogi (+X)
        return {{
            {0.0f, y, curveZ + w * 0.62f},
            {th,   y, curveZ - w * 0.10f},
            {0.0f, y, curveZ - w * 0.38f},
            {-th,  y, curveZ - w * 0.10f},
        }};
    };

    for (int s = 0; s < kSegs; ++s) {
        const float t0 = static_cast<float>(s) / static_cast<float>(kSegs);
        const float t1 = static_cast<float>(s + 1) / static_cast<float>(kSegs);
        const auto r0 = ringCrossSection(t0);
        const auto r1 = ringCrossSection(t1);
        for (int side = 0; side < 4; ++side) {
            const int next = (side + 1) % 4;
            emitQuadHard(r0[side], r0[next], r1[next], r1[side], t0, t1);
        }
    }

    // Bake seam-free smooth normals across the split hard-edge vertices!
    bakeSmoothOutlineNormalsAndMasks(mesh.vertices, mesh.indices, mesh.smoothNormals, mesh.outlineMasks, nullptr);
    return mesh;
}

WickedAnimeRig WickedAnimeRig::createShowcase() {
    WickedAnimeRig rig;
    rig.expressions = ExpressionComponent::makeDefaultVrmSet();
    rig.expressions.setPresetWeight(ExpressionPreset::Happy, 0.55f);
    rig.humanoid.lookAtTarget = {0.0f, 1.48f, 3.2f};

    // Base procedural stage/prop meshes:
    // 0: UV Sphere (tsuba guard / gems)
    // 1: Tapered Pillar / Hilt (Torii shrine & katana hilt)
    // 2: Hard-Edged Diamond Katana Blade (Feature #5 baked smooth-normal outline!)
    // 3: Dynamic Wicked Ribbon Trail
    rig.scene.meshes.push_back(makeUvSphere(24, 32));
    rig.scene.meshes.push_back(makeTaperedLimbMesh(16, 24, 1.0f, 0.86f));
    rig.scene.meshes.push_back(makeHardEdgedKatanaBladeMesh(0.84f, 0.030f, 0.009f));
    rig.trailMeshIndex = rig.scene.meshes.size();
    rig.scene.meshes.push_back(MeshData{"Wicked Ribbon Trail", {}, {}, {}, {}});

    // Stage & Weapon Materials (0..4):
    // 0: Shrine Vermilion Torii Lacquer
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Shrine Vermilion Lacquer", {0.78f, 0.16f, 0.13f, 1.0f}, {0.36f, 0.06f, 0.07f, 1.0f},
        {1.0f, 0.52f, 0.34f, 2.8f}, {0.0f, 0.0f, 0.0f, 0.02f},
        {0.18f, 0.03f, 0.03f, 1.0f}, 0.006f, 0.32f, WickedShaderType::WickedCartoon, 0.86f));
    // 1: Shrine Ebony Stone & Katana Hilt
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Obsidian Shrine Stone", {0.16f, 0.17f, 0.22f, 1.0f}, {0.07f, 0.08f, 0.12f, 1.0f},
        {0.42f, 0.50f, 0.68f, 3.0f}, {0.0f, 0.0f, 0.0f, 0.02f},
        {0.03f, 0.03f, 0.05f, 1.0f}, 0.005f, 0.55f, WickedShaderType::WickedCartoon, 0.85f));
    // 2: Kanzashi / Tsuba Gold
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Katana Tsuba Gold", {0.96f, 0.74f, 0.26f, 1.0f}, {0.54f, 0.32f, 0.08f, 1.0f},
        {1.0f, 0.88f, 0.46f, 2.0f}, {0.08f, 0.05f, 0.01f, 0.04f},
        {0.22f, 0.11f, 0.03f, 1.0f}, 0.003f, 0.18f, WickedShaderType::MToon, 0.92f));
    // 3: Luminous Sakura Spirit Blade
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Sakura Spirit Blade", {1.0f, 0.78f, 0.92f, 1.0f}, {0.72f, 0.36f, 0.68f, 1.0f},
        {1.0f, 0.90f, 1.0f, 1.8f}, {0.62f, 0.24f, 0.48f, 0.40f},
        {0.34f, 0.08f, 0.22f, 1.0f}, 0.0022f, 0.10f, WickedShaderType::MToon, 0.95f, true));
    // 4: Wicked RibbonTrail Spirit Arc
    rig.trailMaterialIndex = rig.scene.materials.size();
    rig.scene.materials.push_back(makeAnimeMaterial(
        "Wicked Spirit Slash Trail", {1.0f, 0.58f, 0.84f, 0.88f}, {0.65f, 0.25f, 0.78f, 0.88f},
        {1.0f, 0.86f, 0.96f, 1.6f}, {0.95f, 0.42f, 0.74f, 0.55f},
        {0.0f, 0.0f, 0.0f, 0.0f}, 0.0f, 0.08f, WickedShaderType::MToon, 0.96f, true));

    // Load Real VRM Character ("Victoria Rubin", CC0 Public Domain) from cached prototype!
    rig.vrmCharacter = std::make_shared<VrmCharacterAsset>(getCachedPrototypeVrm());
    if (rig.vrmCharacter && rig.vrmCharacter->loaded) {
        const std::size_t matBaseOffset = rig.scene.materials.size();
        for (const VrmMaterialInfo& vm : rig.vrmCharacter->materials) {
            WickedShaderType st = WickedShaderType::WickedCartoon;
            if (vm.category == VrmSurfaceCategory::HairFrontBang || vm.category == VrmSurfaceCategory::HairBack) {
                st = WickedShaderType::AnisotropicHair;
            } else if (vm.category == VrmSurfaceCategory::Cloth) {
                st = WickedShaderType::ClothSheen;
            } else if (vm.category == VrmSurfaceCategory::EyeIris || vm.category == VrmSurfaceCategory::EyeWhite ||
                       vm.category == VrmSurfaceCategory::EyeHighlight) {
                st = WickedShaderType::ClearcoatEye;
            }
            MaterialDefinition mdef = makeAnimeMaterial(
                vm.name, vm.baseColor, vm.shadeColor,
                {0.92f, 0.76f, 0.88f, 2.6f}, {0.0f, 0.0f, 0.0f, 0.02f},
                vm.outlineColor, vm.outlineWidthMeters, 0.42f, st, 0.90f, vm.doubleSided);

            // Apply Wicked Engine's VRM_ToonMaterialCustomize rules while preserving embedded VRM texture tint!
            const Vec4 savedBase = mdef.uniform.baseColorFactor;
            bool dummyCastsShadow = true;
            customizeVrmToonMaterial(vm.name, mdef, dummyCastsShadow);
            mdef.uniform.baseColorFactor = savedBase;
            rig.scene.materials.push_back(std::move(mdef));
        }

        // Register VRM submeshes in deterministic anime render order:
        //   1. BodySkin & Cloth & HairBack
        //   2. FaceSkin & FaceMouth
        //   3. EyeWhite, EyeIris, EyeHighlight, FaceBrow, FaceLashLine (writes Stencil bit 0x01!)
        //   4. HairFrontBang (reads Stencil bit 0x01 for Feature #2 See-Through Bangs!)
        struct OrderedSub {
            int priority = 0;
            std::size_t srcMesh = 0;
            std::size_t subIdx = 0;
        };
        std::vector<OrderedSub> ordered;
        for (std::size_t m = 0; m < rig.vrmCharacter->meshes.size(); ++m) {
            auto& sm = rig.vrmCharacter->meshes[m];
            for (std::size_t s = 0; s < sm.submeshes.size(); ++s) {
                auto& sub = sm.submeshes[s];
                sub.sceneMeshSlot = rig.scene.meshes.size();
                sub.sceneMaterialSlot = matBaseOffset + sub.vrmMaterialIndex;
                MeshData slotMesh;
                slotMesh.name = sm.name + "_sub" + std::to_string(s);
                slotMesh.vertices = sm.restVertices;
                slotMesh.indices = sub.indices;
                slotMesh.smoothNormals = sm.bakedSmoothNormals;
                slotMesh.outlineMasks = sm.vertexOutlineMasks;
                rig.scene.meshes.push_back(std::move(slotMesh));

                const VrmSurfaceCategory cat = rig.vrmCharacter->materials[sub.vrmMaterialIndex].category;
                int prio = 10;
                if (cat == VrmSurfaceCategory::HairBack) prio = 5;
                else if (cat == VrmSurfaceCategory::BodySkin || cat == VrmSurfaceCategory::Cloth) prio = 10;
                else if (cat == VrmSurfaceCategory::FaceSkin || cat == VrmSurfaceCategory::FaceMouth) prio = 20;
                else if (cat == VrmSurfaceCategory::EyeWhite) prio = 30;
                else if (cat == VrmSurfaceCategory::EyeIris) prio = 32;
                else if (cat == VrmSurfaceCategory::FaceLashLine) prio = 34;
                else if (cat == VrmSurfaceCategory::FaceBrow) prio = 36;
                else if (cat == VrmSurfaceCategory::EyeHighlight) prio = 38;
                else if (cat == VrmSurfaceCategory::HairFrontBang) prio = 50; // Drawn AFTER eyes/brows for Stencil See-Through!
                ordered.push_back({prio, m, s});
            }
        }
        std::sort(ordered.begin(), ordered.end(), [](const OrderedSub& a, const OrderedSub& b) {
            return a.priority < b.priority;
        });

        for (const OrderedSub& o : ordered) {
            const auto& sub = rig.vrmCharacter->meshes[o.srcMesh].submeshes[o.subIdx];
            const VrmMaterialInfo& vm = rig.vrmCharacter->materials[sub.vrmMaterialIndex];
            ComputedDrawCall dc{};
            dc.meshIndex = sub.sceneMeshSlot;
            dc.materialIndex = sub.sceneMaterialSlot;
            dc.vrmMaterialIndex = static_cast<int>(sub.vrmMaterialIndex);
            dc.isCharacter = true;
            // Wicked VRM rule: Eye, Eyeline, Eyelash, Brow do NOT cast shadows or draw inverted-hull outlines!
            const bool isEyeOrBrow = (vm.category == VrmSurfaceCategory::EyeWhite ||
                                      vm.category == VrmSurfaceCategory::EyeIris ||
                                      vm.category == VrmSurfaceCategory::EyeHighlight ||
                                      vm.category == VrmSurfaceCategory::FaceBrow ||
                                      vm.category == VrmSurfaceCategory::FaceLashLine ||
                                      vm.category == VrmSurfaceCategory::FaceMouth);
            dc.castsShadow = !isEyeOrBrow;
            dc.drawOutline = !isEyeOrBrow;
            rig.vrmSubmeshDraws.push_back(dc);
        }
    }

    auto addStageProp = [&](std::size_t meshIdx, std::size_t matIdx, Vec3 pos, Vec3 scl, Vec3 rot = {},
                            bool followsHand = false, bool castsShad = true, bool outline = true) -> int {
        DrawInstance inst{};
        inst.mesh = meshIdx;
        inst.material = matIdx;
        inst.transform.position = pos;
        inst.transform.scale = scl;
        inst.transform.rotation = rot;
        inst.followsCharacter = followsHand;
        inst.castsShadow = castsShad;
        inst.drawOutline = outline;
        const int idx = static_cast<int>(rig.scene.instances.size());
        rig.scene.instances.push_back(inst);
        return idx;
    };

    // Sakura Spirit Katana (seated directly inside Victoria Rubin's closed right-hand palm!)
    rig.hiltInstance  = addStageProp(1, 1, {0.055f, -0.088f, -0.005f}, {0.013f, 0.095f, 0.013f}, {0.95f, 0.0f, 0.0f}, true, false, true);
    rig.tsubaInstance = addStageProp(0, 2, {0.055f, -0.018f,  0.055f}, {0.038f, 0.009f, 0.038f}, {0.95f, 0.0f, 0.0f}, true, false, true);
    rig.bladeInstance = addStageProp(2, 3, {0.055f, -0.008f,  0.065f}, {1.0f,   1.0f,   1.0f},   {0.95f, 0.0f, 0.0f}, true, true,  true);

    // Majestic Vermilion Shrine Torii Stage behind Victoria Rubin
    addStageProp(1, 0, {-2.15f, 1.75f, -2.95f}, {0.11f, 1.75f, 0.11f}, {0.0f, 0.0f, -0.03f}, false, true, true);
    addStageProp(1, 0, { 2.15f, 1.75f, -2.95f}, {0.11f, 1.75f, 0.11f}, {0.0f, 0.0f,  0.03f}, false, true, true);
    addStageProp(1, 1, {-2.15f, 0.14f, -2.95f}, {0.16f, 0.14f, 0.16f}, {},                   false, true, true);
    addStageProp(1, 1, { 2.15f, 0.14f, -2.95f}, {0.16f, 0.14f, 0.16f}, {},                   false, true, true);
    addStageProp(1, 0, { 0.0f,  3.48f, -2.95f}, {0.10f, 2.75f, 0.12f}, {0.0f, 0.0f, 1.5708f}, false, true, true);
    addStageProp(1, 1, { 0.0f,  3.58f, -2.95f}, {0.06f, 2.84f, 0.14f}, {0.0f, 0.0f, 1.5708f}, false, true, true);
    addStageProp(1, 0, { 0.0f,  2.92f, -2.95f}, {0.072f, 2.38f, 0.085f}, {0.0f, 0.0f, 1.5708f}, false, true, true);
    addStageProp(1, 1, { 0.0f,  3.20f, -2.89f}, {0.11f, 0.20f, 0.042f}, {},                   false, true, true);

    // Populate SpringCollider gizmo descriptors matching Victoria Rubin's proportions (height ~1.72m, head ~1.54m)
    rig.springs.colliders.push_back({"Head Collider", ColliderShape::Sphere, {0.0f, 1.56f, 0.0f}, {}, 0.13f, 0});
    rig.springs.colliders.push_back({"Torso Capsule", ColliderShape::Capsule, {0.0f, 1.36f, 0.0f}, {0.0f, 1.02f, 0.0f}, 0.14f, -1});
    rig.springs.colliders.push_back({"Skirt Sphere", ColliderShape::Sphere, {0.0f, 0.88f, 0.0f}, {}, 0.22f, -1});
    rig.springs.colliders.push_back({"Stage Floor Plane", ColliderShape::Plane, {0.0f, 0.01f, 0.0f}, {0.0f, 1.0f, 0.0f}, 2.0f, -1});

    // Mirror VRM spring-chain count into `springs.nodes` so Editor & gizmo overlays inspect live VRM hair/skirt springs!
    if (rig.vrmCharacter) {
        const std::size_t previewLinks = std::min<std::size_t>(rig.vrmCharacter->springChains.size(), 18u);
        for (std::size_t i = 0; i < previewLinks; ++i) {
            const auto& sc = rig.vrmCharacter->springChains[i];
            SpringNode sn{};
            sn.name = (sc.nodeIndex >= 0 && static_cast<std::size_t>(sc.nodeIndex) < rig.vrmCharacter->nodes.size())
                ? rig.vrmCharacter->nodes[static_cast<std::size_t>(sc.nodeIndex)].name
                : ("VrmSpring_" + std::to_string(i));
            sn.boneLength = sc.boneLength;
            sn.stiffnessForce = sc.stiffness;
            sn.dragForce = sc.dragForce;
            sn.hitRadius = sc.hitRadius;
            rig.springs.nodes.push_back(sn);
        }
    }

    rig.leftFootIK.name = "LeftLegIK";
    rig.leftFootIK.rootPos = {-0.08f, 0.92f, 0.0f};
    rig.leftFootIK.targetPos = {-0.09f, 0.04f, 0.02f};
    rig.leftFootIK.solve();

    rig.rightFootIK.name = "RightLegIK";
    rig.rightFootIK.rootPos = {0.08f, 0.92f, 0.0f};
    rig.rightFootIK.targetPos = {0.09f, 0.04f, 0.02f};
    rig.rightFootIK.solve();

    for (int step = 0; step < 20; ++step) {
        rig.stepSimulation(1.0f / 60.0f, static_cast<float>(step) * (1.0f / 60.0f), {0.0f, 1.48f, 2.85f});
    }
    return rig;
}

void WickedAnimeRig::applyConfig(const WickedEditorConfig& newConfig) {
    config = newConfig;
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
}

void WickedAnimeRig::stepSimulation(float dtSeconds, float elapsedSeconds, Vec3 cameraPosition) {
    constexpr float pi = std::numbers::pi_v<float>;
    const float idleYaw = rootYawRadians + std::sin(elapsedSeconds * 0.55f) * 0.08f;
    // Rotate VRM 0.0 character by 180 degrees around Y so she faces +Z toward the camera!
    const float vrmFacingOffset = (vrmCharacter && vrmCharacter->facesNegativeZInRest) ? pi : 0.0f;
    const Quat facingQuat = quatFromAxisAngle({0.0f, 1.0f, 0.0f}, idleYaw);
    const Quat vrmRootRot = quatFromAxisAngle({0.0f, 1.0f, 0.0f}, vrmFacingOffset + idleYaw);
    lastRootMatrix = translation(rootWorldPosition) * quatToMat4(vrmRootRot);

    expressions.update(dtSeconds);
    humanoid.updateLookAt(headWorldPosition, facingQuat, dtSeconds);

    WeatherWind activeWind = springs.wind;
    activeWind.speed *= (config.springsEnabled ? config.springWindMultiplier : 0.0f);

    if (vrmCharacter && vrmCharacter->loaded) {
        vrmCharacter->updateAndSkinToScene(
            scene, lastRootMatrix, expressions, humanoid, activeWind,
            dtSeconds, elapsedSeconds, cameraPosition, swordSlashActionMode, actionSlashPhase);

        const int headNode = vrmCharacter->findHumanoidNode("head");
        if (headNode >= 0) {
            const Mat4 hw = lastRootMatrix * vrmCharacter->nodes[static_cast<std::size_t>(headNode)].worldMatrix;
            lastHeadMatrix = hw;
            // Face center is ~6.5cm above head neck-base pivot along head up
            headWorldPosition = {hw(0, 3) + hw(0, 1) * 0.065f, hw(1, 3) + hw(1, 1) * 0.065f, hw(2, 3) + hw(2, 1) * 0.065f};
            // In VRM 0.0 local head space, forward is -Z and right is -X; after lastRootMatrix (180 deg Y), -Z maps to +Z!
            headForwardWorld = normalize(Vec3{-hw(0, 2), -hw(1, 2), -hw(2, 2)});
            headRightWorld = normalize(Vec3{-hw(0, 0), -hw(1, 0), -hw(2, 0)});
        }

        const int rHandNode = vrmCharacter->findHumanoidNode("rightHand");
        if (rHandNode >= 0) {
            lastRightHandMatrix = lastRootMatrix * vrmCharacter->nodes[static_cast<std::size_t>(rHandNode)].worldMatrix;
        } else {
            lastRightHandMatrix = translation({-0.28f, 1.05f, 0.22f});
        }

        // Sync live VRM spring tails into `springs.nodes` for Editor viewport gizmos!
        const std::size_t nSync = std::min(springs.nodes.size(), vrmCharacter->springChains.size());
        for (std::size_t i = 0; i < nSync; ++i) {
            const auto& sc = vrmCharacter->springChains[i];
            springs.nodes[i].worldRoot = vrmCharacter->getNodeWorldPosition(sc.nodeIndex, lastRootMatrix);
            springs.nodes[i].currentTail = sc.currentTailWorld;
            springs.nodes[i].initialized = sc.initialized;
        }
    }

    leftFootIK.solve();
    rightFootIK.solve();

    // Update luminous Wicked RibbonTrail sweeping from the katana blade in Victoria Rubin's hand!
    bladeTrail.clear();
    if (config.ribbonTrailsEnabled) {
        const Vec4 bladeTipW4 = lastRightHandMatrix * Vec4{0.0f, 0.56f, 0.58f, 1.0f};
        const Vec3 bladeTipW{bladeTipW4.x, bladeTipW4.y, bladeTipW4.z};
        constexpr int kArcPoints = 16;
        for (int i = 0; i < kArcPoints; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kArcPoints - 1);
            const float sweep = u * (swordSlashActionMode ? 2.55f : 1.95f);
            const float radius = 0.68f + 0.16f * std::sin(u * 3.14159f);
            const Vec3 arcPt{
                lerp(bladeTipW.x, rootWorldPosition.x + std::cos(elapsedSeconds * 1.4f - sweep) * radius, u * 0.85f),
                lerp(bladeTipW.y, rootWorldPosition.y + 1.12f + std::sin(sweep * 1.1f) * 0.34f, u * 0.85f),
                lerp(bladeTipW.z, rootWorldPosition.z + std::sin(elapsedSeconds * 1.4f - sweep) * radius * 0.65f + 0.22f, u * 0.85f)};
            const Vec4 ptCol = mix(Vec4{1.0f, 0.92f, 0.68f, 0.92f}, Vec4{1.0f, 0.42f, 0.80f, 0.82f}, u);
            bladeTrail.addPoint(arcPt, 0.11f * (1.0f - u * 0.55f), ptCol);
        }
        scene.meshes[trailMeshIndex] = bladeTrail.buildCameraFacingMesh(cameraPosition);
    } else {
        scene.meshes[trailMeshIndex].vertices.clear();
        scene.meshes[trailMeshIndex].indices.clear();
    }
}

std::vector<ComputedDrawCall> WickedAnimeRig::buildDrawCalls(float /*elapsedSeconds*/) const {
    std::vector<ComputedDrawCall> calls;
    calls.reserve(vrmSubmeshDraws.size() + scene.instances.size() + 1u);

    // 1. Real VRM Character Submeshes (already skinned in character-local space -> transform by lastRootMatrix!)
    const float sadWeight = expressions.getPresetWeight(ExpressionPreset::Sad);
    for (ComputedDrawCall dc : vrmSubmeshDraws) {
        // Hide VRoid's `EyeExtra` tear-drop overlay material (index 8) unless Sad/Sorrow expression is active!
        if (dc.vrmMaterialIndex == 8 && sadWeight < 0.25f) continue;
        dc.worldMatrix = lastRootMatrix;
        calls.push_back(dc);
    }

    // 2. Hand-held Spirit Katana + Shrine Torii Stage Props
    for (std::size_t i = 0; i < scene.instances.size(); ++i) {
        const DrawInstance& inst = scene.instances[i];
        if (!renderEnvironment && !inst.followsCharacter) continue;
        ComputedDrawCall call{};
        call.meshIndex = inst.mesh;
        call.materialIndex = inst.material;
        call.vrmMaterialIndex = -1;
        call.castsShadow = inst.castsShadow;
        call.drawOutline = inst.drawOutline;
        call.isCharacter = inst.followsCharacter;
        const Mat4 localMat = inst.transform.matrix();
        call.worldMatrix = inst.followsCharacter ? (lastRightHandMatrix * localMat) : localMat;
        calls.push_back(call);
    }

    // 3. Wicked RibbonTrail Spirit Slash
    if (config.ribbonTrailsEnabled && !scene.meshes[trailMeshIndex].indices.empty()) {
        ComputedDrawCall trailCall{};
        trailCall.meshIndex = trailMeshIndex;
        trailCall.materialIndex = trailMaterialIndex;
        trailCall.vrmMaterialIndex = -1;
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
    if (vrmCharacter && vrmCharacter->loaded) {
        const Vec3 hips = vrmCharacter->getNodeWorldPosition(vrmCharacter->findHumanoidNode("hips"), lastRootMatrix);
        const Vec3 chest = vrmCharacter->getNodeWorldPosition(vrmCharacter->findHumanoidNode("chest"), lastRootMatrix);
        const Vec3 lFoot = vrmCharacter->getNodeWorldPosition(vrmCharacter->findHumanoidNode("leftFoot"), lastRootMatrix);
        const Vec3 rFoot = vrmCharacter->getNodeWorldPosition(vrmCharacter->findHumanoidNode("rightFoot"), lastRootMatrix);
        const Vec3 lKnee = vrmCharacter->getNodeWorldPosition(vrmCharacter->findHumanoidNode("leftLowerLeg"), lastRootMatrix);
        const Vec3 rKnee = vrmCharacter->getNodeWorldPosition(vrmCharacter->findHumanoidNode("rightLowerLeg"), lastRootMatrix);
        out.push_back({hips, chest, 0.14f});
        out.push_back({headWorldPosition - Vec3{0.0f, 0.05f, 0.0f}, headWorldPosition + Vec3{0.0f, 0.06f, 0.0f}, 0.12f});
        out.push_back({lFoot, lKnee, 0.065f});
        out.push_back({rFoot, rKnee, 0.065f});
    } else {
        out.push_back({{0.0f, 0.92f, 0.0f}, {0.0f, 1.42f, 0.0f}, 0.16f});
    }
    return out;
}

} // namespace sakura::anime
