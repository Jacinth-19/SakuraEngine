#include "sakura/engine/ShaderGraph.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <unordered_map>

namespace sakura {

namespace {

float hash2D(float x, float y) noexcept {
    const float h = std::sin(x * 127.1f + y * 311.7f) * 43758.5453f;
    return h - std::floor(h);
}

float voronoi2D(Vec2 uv, float scale) noexcept {
    const float sx = uv.x * scale;
    const float sy = uv.y * scale;
    const float ix = std::floor(sx);
    const float iy = std::floor(sy);
    const float fx = sx - ix;
    const float fy = sy - iy;
    float minDist = 8.0f;
    for (int oy = -1; oy <= 1; ++oy) {
        for (int ox = -1; ox <= 1; ++ox) {
            const float rx = static_cast<float>(ox) + hash2D(ix + ox, iy + oy) - fx;
            const float ry = static_cast<float>(oy) + hash2D(iy + oy + 19.0f, ix + ox + 7.0f) - fy;
            minDist = std::min(minDist, std::sqrt(rx * rx + ry * ry));
        }
    }
    return saturate(minDist);
}

} // namespace

std::uint32_t ShaderGraph::addNode(ShaderNodeType type, float x, float y, const std::string& customTitle) {
    ShaderNode n;
    n.id = nextId_++;
    n.type = type;
    n.posX = x;
    n.posY = y;

    auto inPin = [&](const char* nm, ShaderPinType pt, Vec4 def = {0.0f, 0.0f, 0.0f, 1.0f}) {
        n.inputs.push_back(ShaderPin{nextId_++, nm, pt, false, def});
    };
    auto outPin = [&](const char* nm, ShaderPinType pt) {
        n.outputs.push_back(ShaderPin{nextId_++, nm, pt, true, {}});
    };

    switch (type) {
    case ShaderNodeType::UV:
        n.title = "UV Coordinates";
        outPin("UV", ShaderPinType::Vec2);
        break;
    case ShaderNodeType::NormalVector:
        n.title = "World Normal";
        outPin("N", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::ViewDirection:
        n.title = "View Dir (V)";
        outPin("V", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::LightDirection:
        n.title = "Light Dir (L)";
        outPin("L", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::Time:
        n.title = "Scene Time";
        outPin("Seconds", ShaderPinType::Float);
        break;
    case ShaderNodeType::FloatConst:
        n.title = "Scalar Parameter";
        n.param0 = {0.5f, 0.0f, 0.0f, 0.0f};
        outPin("Value", ShaderPinType::Float);
        break;
    case ShaderNodeType::ColorConst:
        n.title = "Anime Albedo Color";
        n.param0 = {1.0f, 0.80f, 0.72f, 1.0f};
        outPin("RGBA", ShaderPinType::Vec4);
        break;
    case ShaderNodeType::Add:
        n.title = "Add";
        inPin("A", ShaderPinType::Vec3);
        inPin("B", ShaderPinType::Vec3);
        outPin("Sum", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::Multiply:
        n.title = "Multiply";
        inPin("A", ShaderPinType::Vec3, {1.0f, 1.0f, 1.0f, 1.0f});
        inPin("B", ShaderPinType::Vec3, {1.0f, 1.0f, 1.0f, 1.0f});
        outPin("Product", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::Lerp:
        n.title = "Mix / Lerp";
        inPin("A", ShaderPinType::Vec3, {0.82f, 0.50f, 0.48f, 1.0f});
        inPin("B", ShaderPinType::Vec3, {1.0f, 0.82f, 0.74f, 1.0f});
        inPin("T", ShaderPinType::Float, {0.5f, 0.0f, 0.0f, 1.0f});
        outPin("Result", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::Dot:
        n.title = "Dot Product";
        inPin("A", ShaderPinType::Vec3);
        inPin("B", ShaderPinType::Vec3);
        outPin("Dot", ShaderPinType::Float);
        break;
    case ShaderNodeType::VoronoiNoise:
        n.title = "Spirit Voronoi Cells";
        n.param0 = {6.0f, 1.0f, 0.0f, 0.0f};
        inPin("UV", ShaderPinType::Vec2);
        outPin("Cell", ShaderPinType::Float);
        break;
    case ShaderNodeType::ToonRampStep:
        n.title = "Cel Toon Ramp";
        n.param0 = {0.02f, 0.06f, 0.0f, 0.0f};
        inPin("NdotL", ShaderPinType::Float);
        outPin("Ramp", ShaderPinType::Float);
        break;
    case ShaderNodeType::WickedCartoonSSS:
        n.title = "Wicked Cartoon 2-Stage SSS";
        n.param0 = {1.0f, 0.58f, 0.56f, 0.50f}; // Wicked skin SSS rgb + wrap
        inPin("Normal", ShaderPinType::Vec3);
        inPin("LightDir", ShaderPinType::Vec3);
        outPin("SSS Ramp", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::SdfFaceShadow:
        n.title = "Anime SDF Face Shadow";
        n.param0 = {0.055f, 0.0f, 0.0f, 0.0f};
        inPin("UV", ShaderPinType::Vec2);
        inPin("LightDir", ShaderPinType::Vec3);
        outPin("Mask", ShaderPinType::Float);
        break;
    case ShaderNodeType::KajiyaHairSpecular:
        n.title = "Kajiya-Kay Angel Ring";
        n.param0 = {-0.18f, 0.24f, 64.0f, 1.0f};
        n.param1 = {0.52f, 0.78f, 1.0f, 1.0f};
        inPin("Normal", ShaderPinType::Vec3);
        inPin("ViewDir", ShaderPinType::Vec3);
        inPin("LightDir", ShaderPinType::Vec3);
        outPin("SpecRGB", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::FresnelRim:
        n.title = "Anime Rim Light";
        n.param0 = {0.96f, 0.62f, 0.84f, 2.8f}; // color + power
        inPin("Normal", ShaderPinType::Vec3);
        inPin("ViewDir", ShaderPinType::Vec3);
        outPin("RimRGB", ShaderPinType::Vec3);
        break;
    case ShaderNodeType::HalftoneScreentone:
        n.title = "Manga Halftone Dots";
        n.param0 = {24.0f, 0.45f, 0.0f, 0.0f};
        inPin("UV", ShaderPinType::Vec2);
        inPin("Shade", ShaderPinType::Float, {0.5f, 0.0f, 0.0f, 1.0f});
        outPin("Tone", ShaderPinType::Float);
        break;
    case ShaderNodeType::AnimeToonMaster:
        n.title = "Anime Toon Master";
        inPin("BaseColor", ShaderPinType::Vec3, {1.0f, 0.80f, 0.72f, 1.0f});
        inPin("ShadeRamp", ShaderPinType::Vec3, {1.0f, 1.0f, 1.0f, 1.0f});
        inPin("EmissiveRim", ShaderPinType::Vec3, {0.0f, 0.0f, 0.0f, 1.0f});
        inPin("OutlineWidth", ShaderPinType::Float, {0.0085f, 0.0f, 0.0f, 1.0f});
        break;
    case ShaderNodeType::PBRMaster:
        n.title = "Wicked PBR Master";
        inPin("Albedo", ShaderPinType::Vec3, {0.85f, 0.85f, 0.90f, 1.0f});
        inPin("Roughness", ShaderPinType::Float, {0.35f, 0.0f, 0.0f, 1.0f});
        inPin("Metallic", ShaderPinType::Float, {0.0f, 0.0f, 0.0f, 1.0f});
        inPin("Emissive", ShaderPinType::Vec3, {0.0f, 0.0f, 0.0f, 1.0f});
        break;
    }

    if (!customTitle.empty()) {
        n.title = customTitle;
    }
    nodes_.push_back(std::move(n));
    return nodes_.back().id;
}

const ShaderNode* ShaderGraph::findNode(std::uint32_t id) const noexcept {
    for (const ShaderNode& n : nodes_) {
        if (n.id == id) return &n;
    }
    return nullptr;
}

bool ShaderGraph::connect(std::uint32_t fromNode, std::uint32_t fromPinIdx, std::uint32_t toNode, std::uint32_t toPinIdx) {
    if (fromNode == toNode) {
        return false;
    }
    const ShaderNode* src = findNode(fromNode);
    const ShaderNode* dst = findNode(toNode);
    if (src == nullptr || dst == nullptr ||
        fromPinIdx >= src->outputs.size() || toPinIdx >= dst->inputs.size()) {
        return false;
    }

    disconnectTo(toNode, dst->inputs[toPinIdx].id);
    links_.push_back(ShaderLink{nextId_++, fromNode, src->outputs[fromPinIdx].id, toNode, dst->inputs[toPinIdx].id});

    std::vector<std::uint32_t> order;
    if (!topologicalSort(order)) {
        links_.pop_back(); // reject cycle!
        return false;
    }
    return true;
}

bool ShaderGraph::disconnectTo(std::uint32_t toNode, std::uint32_t toPinId) {
    const auto oldSize = links_.size();
    links_.erase(std::remove_if(links_.begin(), links_.end(), [&](const ShaderLink& l) {
        return l.toNode == toNode && l.toPin == toPinId;
    }), links_.end());
    return links_.size() != oldSize;
}

bool ShaderGraph::topologicalSort(std::vector<std::uint32_t>& sortedNodeIds) const {
    sortedNodeIds.clear();
    std::unordered_map<std::uint32_t, int> inDegree;
    for (const ShaderNode& n : nodes_) {
        inDegree[n.id] = 0;
    }
    for (const ShaderLink& l : links_) {
        inDegree[l.toNode]++;
    }

    std::vector<std::uint32_t> queue;
    for (const ShaderNode& n : nodes_) {
        if (inDegree[n.id] == 0) {
            queue.push_back(n.id);
        }
    }

    std::size_t head = 0;
    while (head < queue.size()) {
        const std::uint32_t curr = queue[head++];
        sortedNodeIds.push_back(curr);
        for (const ShaderLink& l : links_) {
            if (l.fromNode == curr) {
                if (--inDegree[l.toNode] == 0) {
                    queue.push_back(l.toNode);
                }
            }
        }
    }
    return sortedNodeIds.size() == nodes_.size();
}

Vec4 ShaderGraph::evaluateSurface(const ShaderEvalContext& ctx) const {
    std::vector<std::uint32_t> order;
    if (!topologicalSort(order)) {
        return {1.0f, 0.0f, 1.0f, 1.0f};
    }

    std::unordered_map<std::uint32_t, Vec4> pinValues;

    auto readInput = [&](const ShaderNode& n, std::size_t idx) -> Vec4 {
        if (idx >= n.inputs.size()) return {};
        const std::uint32_t pid = n.inputs[idx].id;
        for (const ShaderLink& l : links_) {
            if (l.toNode == n.id && l.toPin == pid) {
                const auto it = pinValues.find(l.fromPin);
                if (it != pinValues.end()) {
                    return it->second;
                }
            }
        }
        return n.inputs[idx].defaultValue;
    };

    Vec4 masterOut{0.9f, 0.7f, 0.75f, 1.0f};

    for (std::uint32_t nid : order) {
        const ShaderNode* np = findNode(nid);
        if (np == nullptr) continue;
        const ShaderNode& n = *np;
        Vec4 out{0.0f, 0.0f, 0.0f, 1.0f};

        switch (n.type) {
        case ShaderNodeType::UV:
            out = {ctx.uv.x, ctx.uv.y, 0.0f, 1.0f};
            break;
        case ShaderNodeType::NormalVector:
            out = {ctx.normal.x, ctx.normal.y, ctx.normal.z, 1.0f};
            break;
        case ShaderNodeType::ViewDirection:
            out = {ctx.viewDir.x, ctx.viewDir.y, ctx.viewDir.z, 1.0f};
            break;
        case ShaderNodeType::LightDirection:
            out = {ctx.lightDir.x, ctx.lightDir.y, ctx.lightDir.z, 1.0f};
            break;
        case ShaderNodeType::Time:
            out = {ctx.time, ctx.time, ctx.time, 1.0f};
            break;
        case ShaderNodeType::FloatConst:
            out = {n.param0.x, n.param0.x, n.param0.x, 1.0f};
            break;
        case ShaderNodeType::ColorConst:
            out = n.param0;
            break;
        case ShaderNodeType::Add: {
            const Vec4 a = readInput(n, 0);
            const Vec4 b = readInput(n, 1);
            out = {a.x + b.x, a.y + b.y, a.z + b.z, 1.0f};
            break;
        }
        case ShaderNodeType::Multiply: {
            const Vec4 a = readInput(n, 0);
            const Vec4 b = readInput(n, 1);
            out = {a.x * b.x, a.y * b.y, a.z * b.z, 1.0f};
            break;
        }
        case ShaderNodeType::Lerp: {
            const Vec4 a = readInput(n, 0);
            const Vec4 b = readInput(n, 1);
            const float t = saturate(readInput(n, 2).x);
            out = {lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t), 1.0f};
            break;
        }
        case ShaderNodeType::Dot: {
            const Vec4 a = readInput(n, 0);
            const Vec4 b = readInput(n, 1);
            const float d = a.x * b.x + a.y * b.y + a.z * b.z;
            out = {d, d, d, 1.0f};
            break;
        }
        case ShaderNodeType::VoronoiNoise: {
            const Vec4 uv = readInput(n, 0);
            const float c = voronoi2D({uv.x + ctx.time * 0.12f, uv.y - ctx.time * 0.08f}, std::max(n.param0.x, 1.0f));
            out = {c, c, c, 1.0f};
            break;
        }
        case ShaderNodeType::ToonRampStep: {
            const float ndl = readInput(n, 0).x;
            const float r = smoothstep(n.param0.x, n.param0.y, ndl);
            out = {r, r, r, 1.0f};
            break;
        }
        case ShaderNodeType::WickedCartoonSSS: {
            const Vec4 nv = readInput(n, 0);
            const Vec4 lv = readInput(n, 1);
            const Vec3 N = normalize(Vec3{nv.x, nv.y, nv.z});
            const Vec3 L = normalize(Vec3{lv.x, lv.y, lv.z});
            const float wrap = clamp(n.param0.w, 0.0f, 0.95f);
            float sssBand = (dot(N, L) + wrap) / (1.0f + wrap);
            sssBand = smoothstep(0.005f, 0.055f, sssBand);
            const Vec3 sssCol{n.param0.x, n.param0.y, n.param0.z};
            const Vec3 tinted{
                (sssBand + sssCol.x * 0.42f) / (1.0f + sssCol.x * 0.42f),
                (sssBand + sssCol.y * 0.42f) / (1.0f + sssCol.y * 0.42f),
                (sssBand + sssCol.z * 0.42f) / (1.0f + sssCol.z * 0.42f)};
            out = {tinted.x, tinted.y, tinted.z, 1.0f};
            break;
        }
        case ShaderNodeType::SdfFaceShadow: {
            const Vec4 uv = readInput(n, 0);
            const Vec4 lv = readInput(n, 1);
            const float uCentered = uv.x * 2.0f - 1.0f;
            const float vCentered = uv.y * 2.0f - 1.0f;
            const float mirroredU = (lv.x >= 0.0f) ? uCentered : -uCentered;
            const float sdf = saturate(0.52f + 0.36f * mirroredU + 0.14f * std::cos(vCentered * 2.4f));
            const float thresh = 1.0f - saturate(lv.z * 0.5f + 0.5f);
            const float m = smoothstep(thresh - n.param0.x, thresh + n.param0.x, sdf);
            out = {m, m, m, 1.0f};
            break;
        }
        case ShaderNodeType::KajiyaHairSpecular: {
            const Vec4 nv = readInput(n, 0);
            const Vec4 vv = readInput(n, 1);
            const Vec4 lv = readInput(n, 2);
            const Vec3 N = normalize(Vec3{nv.x, nv.y, nv.z});
            const Vec3 V = normalize(Vec3{vv.x, vv.y, vv.z});
            const Vec3 L = normalize(Vec3{lv.x, lv.y, lv.z});
            const Vec3 H = normalize(V + L);
            const Vec3 bitan = normalize(cross(N, ctx.tangent));
            const Vec3 T1 = normalize(bitan + N * n.param0.x);
            const Vec3 T2 = normalize(bitan + N * n.param0.y);
            const float th1 = dot(T1, H);
            const float th2 = dot(T2, H);
            const float s1 = std::pow(std::sqrt(std::max(0.0f, 1.0f - th1 * th1)), std::max(n.param0.z, 4.0f));
            const float s2 = std::pow(std::sqrt(std::max(0.0f, 1.0f - th2 * th2)), std::max(n.param0.z * 0.45f, 4.0f));
            const float band1 = smoothstep(0.65f, 0.88f, s1) * 0.55f;
            const float band2 = smoothstep(0.55f, 0.85f, s2) * 0.42f;
            out = {
                band1 + band2 * n.param1.x,
                band1 + band2 * n.param1.y,
                band1 + band2 * n.param1.z,
                1.0f};
            break;
        }
        case ShaderNodeType::FresnelRim: {
            const Vec4 nv = readInput(n, 0);
            const Vec4 vv = readInput(n, 1);
            const float ndv = saturate(nv.x * vv.x + nv.y * vv.y + nv.z * vv.z);
            const float rim = std::pow(1.0f - ndv, std::max(n.param0.w, 0.5f));
            const float qRim = smoothstep(0.42f, 0.68f, rim);
            out = {n.param0.x * qRim, n.param0.y * qRim, n.param0.z * qRim, 1.0f};
            break;
        }
        case ShaderNodeType::HalftoneScreentone: {
            const Vec4 uv = readInput(n, 0);
            const float shade = saturate(readInput(n, 1).x);
            const float gx = std::sin(uv.x * n.param0.x * 6.2831853f) * 0.5f + 0.5f;
            const float gy = std::sin(uv.y * n.param0.x * 6.2831853f) * 0.5f + 0.5f;
            const float dotField = gx * gy;
            const float ht = (shade > n.param0.y || dotField < shade * 1.4f) ? 1.0f : 0.42f;
            out = {ht, ht, ht, 1.0f};
            break;
        }
        case ShaderNodeType::AnimeToonMaster: {
            const Vec4 base = readInput(n, 0);
            const Vec4 ramp = readInput(n, 1);
            const Vec4 rim = readInput(n, 2);
            masterOut = {
                saturate(base.x * ramp.x + rim.x),
                saturate(base.y * ramp.y + rim.y),
                saturate(base.z * ramp.z + rim.z),
                1.0f};
            break;
        }
        case ShaderNodeType::PBRMaster: {
            const Vec4 albedo = readInput(n, 0);
            const float rough = saturate(readInput(n, 1).x);
            const Vec4 emi = readInput(n, 3);
            const float ndl = saturate(dot(ctx.normal, ctx.lightDir));
            const Vec3 H = normalize(ctx.viewDir + ctx.lightDir);
            const float spec = std::pow(saturate(dot(ctx.normal, H)), lerp(128.0f, 8.0f, rough)) * (1.0f - rough * 0.75f);
            masterOut = {
                saturate(albedo.x * (0.25f + 0.75f * ndl) + spec + emi.x),
                saturate(albedo.y * (0.25f + 0.75f * ndl) + spec + emi.y),
                saturate(albedo.z * (0.25f + 0.75f * ndl) + spec + emi.z),
                1.0f};
            break;
        }
        }

        if (!n.outputs.empty()) {
            pinValues[n.outputs[0].id] = out;
        }
    }
    return masterOut;
}

std::string ShaderGraph::compileToGLSL() const {
    std::vector<std::uint32_t> order;
    if (!topologicalSort(order)) {
        return "// [ShaderGraph Error] Graph contains a dependency cycle.\n";
    }

    std::ostringstream glsl;
    glsl << "// Auto-generated by SakuraEngine Visual Anime ShaderGraph: " << name << "\n";
    glsl << "#version 450\n";
    glsl << "layout(location = 0) in vec2 vUV;\n";
    glsl << "layout(location = 1) in vec3 vWorldNormal;\n";
    glsl << "layout(location = 2) in vec3 vViewDir;\n";
    glsl << "layout(location = 0) out vec4 outFragColor;\n";
    glsl << "uniform vec3 uLightDir;\n";
    glsl << "uniform float uTime;\n\n";
    glsl << "void main() {\n";
    glsl << "    vec3 N = normalize(vWorldNormal);\n";
    glsl << "    vec3 V = normalize(vViewDir);\n";
    glsl << "    vec3 L = normalize(uLightDir);\n";

    auto findSourceExpr = [&](const ShaderNode& n, std::size_t pinIdx) -> std::string {
        if (pinIdx >= n.inputs.size()) return "vec3(0.0)";
        const std::uint32_t pid = n.inputs[pinIdx].id;
        for (const ShaderLink& l : links_) {
            if (l.toNode == n.id && l.toPin == pid) {
                std::string s = "n";
                s += std::to_string(l.fromNode);
                return s;
            }
        }
        const Vec4 d = n.inputs[pinIdx].defaultValue;
        std::ostringstream def;
        if (n.inputs[pinIdx].type == ShaderPinType::Float) {
            def << "vec3(" << d.x << ")";
        } else {
            def << "vec3(" << d.x << ", " << d.y << ", " << d.z << ")";
        }
        return def.str();
    };

    std::string finalExpr = "vec3(1.0, 0.8, 0.75)";
    for (std::uint32_t nid : order) {
        const ShaderNode* np = findNode(nid);
        if (np == nullptr) continue;
        const ShaderNode& n = *np;
        std::string v = "n";
        v += std::to_string(n.id);

        switch (n.type) {
        case ShaderNodeType::UV:
            glsl << "    vec3 " << v << " = vec3(vUV, 0.0);\n";
            break;
        case ShaderNodeType::NormalVector:
            glsl << "    vec3 " << v << " = N;\n";
            break;
        case ShaderNodeType::ViewDirection:
            glsl << "    vec3 " << v << " = V;\n";
            break;
        case ShaderNodeType::LightDirection:
            glsl << "    vec3 " << v << " = L;\n";
            break;
        case ShaderNodeType::Time:
            glsl << "    vec3 " << v << " = vec3(uTime);\n";
            break;
        case ShaderNodeType::FloatConst:
            glsl << "    vec3 " << v << " = vec3(" << n.param0.x << ");\n";
            break;
        case ShaderNodeType::ColorConst:
            glsl << "    vec3 " << v << " = vec3(" << n.param0.x << ", " << n.param0.y << ", " << n.param0.z << ");\n";
            break;
        case ShaderNodeType::Add:
            glsl << "    vec3 " << v << " = " << findSourceExpr(n, 0) << " + " << findSourceExpr(n, 1) << ";\n";
            break;
        case ShaderNodeType::Multiply:
            glsl << "    vec3 " << v << " = " << findSourceExpr(n, 0) << " * " << findSourceExpr(n, 1) << ";\n";
            break;
        case ShaderNodeType::Lerp:
            glsl << "    vec3 " << v << " = mix(" << findSourceExpr(n, 0) << ", " << findSourceExpr(n, 1)
                 << ", clamp((" << findSourceExpr(n, 2) << ").x, 0.0, 1.0));\n";
            break;
        case ShaderNodeType::Dot:
            glsl << "    vec3 " << v << " = vec3(dot(" << findSourceExpr(n, 0) << ", " << findSourceExpr(n, 1) << "));\n";
            break;
        case ShaderNodeType::VoronoiNoise:
            glsl << "    vec3 " << v << " = vec3(fract(sin(dot(" << findSourceExpr(n, 0) << ".xy * " << n.param0.x
                 << " + uTime, vec2(12.9898,78.233))) * 43758.5453));\n";
            break;
        case ShaderNodeType::ToonRampStep:
            glsl << "    vec3 " << v << " = vec3(smoothstep(" << n.param0.x << ", " << n.param0.y << ", (" << findSourceExpr(n, 0) << ").x));\n";
            break;
        case ShaderNodeType::WickedCartoonSSS:
            glsl << "    float sss_" << n.id << " = smoothstep(0.005, 0.055, (dot(" << findSourceExpr(n, 0) << ", " << findSourceExpr(n, 1)
                 << ") + " << n.param0.w << ") / (1.0 + " << n.param0.w << "));\n";
            glsl << "    vec3 " << v << " = (vec3(sss_" << n.id << ") + vec3(" << n.param0.x << ", " << n.param0.y << ", " << n.param0.z
                 << ") * 0.42) / (vec3(1.0) + vec3(" << n.param0.x << ", " << n.param0.y << ", " << n.param0.z << ") * 0.42);\n";
            break;
        case ShaderNodeType::SdfFaceShadow:
            glsl << "    vec3 " << v << " = vec3(smoothstep(0.42, 0.54, 0.52 + 0.36 * ((" << findSourceExpr(n, 0) << ").x * 2.0 - 1.0)));\n";
            break;
        case ShaderNodeType::KajiyaHairSpecular:
            glsl << "    vec3 " << v << " = vec3(" << n.param1.x << ", " << n.param1.y << ", " << n.param1.z
                 << ") * pow(max(dot(normalize(" << findSourceExpr(n, 1) << " + " << findSourceExpr(n, 2) << "), "
                 << findSourceExpr(n, 0) << "), 0.0), " << n.param0.z << ");\n";
            break;
        case ShaderNodeType::FresnelRim:
            glsl << "    vec3 " << v << " = vec3(" << n.param0.x << ", " << n.param0.y << ", " << n.param0.z
                 << ") * smoothstep(0.42, 0.68, pow(1.0 - clamp(dot(" << findSourceExpr(n, 0) << ", "
                 << findSourceExpr(n, 1) << "), 0.0, 1.0), " << n.param0.w << "));\n";
            break;
        case ShaderNodeType::HalftoneScreentone:
            glsl << "    vec3 " << v << " = vec3(step(0.35, (" << findSourceExpr(n, 1) << ").x));\n";
            break;
        case ShaderNodeType::AnimeToonMaster:
            finalExpr = "clamp(" + findSourceExpr(n, 0) + " * " + findSourceExpr(n, 1) + " + " + findSourceExpr(n, 2) + ", 0.0, 1.0)";
            break;
        case ShaderNodeType::PBRMaster:
            finalExpr = "clamp(" + findSourceExpr(n, 0) + " + " + findSourceExpr(n, 3) + ", 0.0, 1.0)";
            break;
        }
    }

    glsl << "    outFragColor = vec4(" << finalExpr << ", 1.0);\n";
    glsl << "}\n";
    return glsl.str();
}

std::vector<std::uint8_t> ShaderGraph::renderPreviewSphereRGBA(std::uint32_t size, float timeSec) const {
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4u, 0u);
    const Vec3 lightDir = normalize(Vec3{-0.45f, 0.68f, 0.58f});

    for (std::uint32_t py = 0; py < size; ++py) {
        const float ny = 1.0f - (static_cast<float>(py) + 0.5f) / static_cast<float>(size) * 2.0f;
        for (std::uint32_t px = 0; px < size; ++px) {
            const float nx = (static_cast<float>(px) + 0.5f) / static_cast<float>(size) * 2.0f - 1.0f;
            const float r2 = nx * nx + ny * ny;
            const std::size_t idx = (static_cast<std::size_t>(py) * size + px) * 4u;

            if (r2 > 0.88f) {
                // Subtle checker backdrop + crisp anime outline ring around the sphere
                const bool isOutline = (r2 <= 0.94f);
                if (isOutline) {
                    rgba[idx + 0] = 36u;
                    rgba[idx + 1] = 24u;
                    rgba[idx + 2] = 52u;
                    rgba[idx + 3] = 255u;
                } else {
                    const bool odd = (((px / 12u) + (py / 12u)) & 1u) != 0u;
                    const std::uint8_t bg = odd ? 34u : 24u;
                    rgba[idx + 0] = bg;
                    rgba[idx + 1] = bg + 2u;
                    rgba[idx + 2] = bg + 12u;
                    rgba[idx + 3] = 255u;
                }
                continue;
            }

            const float sx = nx / std::sqrt(0.88f);
            const float sy = ny / std::sqrt(0.88f);
            const float sz = std::sqrt(std::max(0.0f, 1.0f - sx * sx - sy * sy));

            ShaderEvalContext ctx;
            ctx.normal = normalize(Vec3{sx, sy, sz});
            ctx.tangent = normalize(Vec3{-sz, 0.0f, sx});
            ctx.viewDir = {0.0f, 0.0f, 1.0f};
            ctx.lightDir = lightDir;
            ctx.uv = {sx * 0.5f + 0.5f, 0.5f - sy * 0.5f};
            ctx.time = timeSec;

            const Vec4 col = evaluateSurface(ctx);
            rgba[idx + 0] = static_cast<std::uint8_t>(clamp(std::pow(saturate(col.x), 1.0f / 2.2f) * 255.0f, 0.0f, 255.0f));
            rgba[idx + 1] = static_cast<std::uint8_t>(clamp(std::pow(saturate(col.y), 1.0f / 2.2f) * 255.0f, 0.0f, 255.0f));
            rgba[idx + 2] = static_cast<std::uint8_t>(clamp(std::pow(saturate(col.z), 1.0f / 2.2f) * 255.0f, 0.0f, 255.0f));
            rgba[idx + 3] = 255u;
        }
    }
    return rgba;
}

ShaderGraph ShaderGraph::makeAnimeSkinSdfPreset() {
    ShaderGraph g;
    g.name = "SakuraToonSkin_SDF";
    const auto nN = g.addNode(ShaderNodeType::NormalVector, 26.0f, 34.0f);
    const auto nL = g.addNode(ShaderNodeType::LightDirection, 26.0f, 152.0f);
    const auto nV = g.addNode(ShaderNodeType::ViewDirection, 26.0f, 270.0f);
    const auto nCol = g.addNode(ShaderNodeType::ColorConst, 286.0f, 20.0f, "Porcelain Skin Base");
    const auto nSSS = g.addNode(ShaderNodeType::WickedCartoonSSS, 286.0f, 148.0f);
    const auto nRim = g.addNode(ShaderNodeType::FresnelRim, 286.0f, 300.0f);
    const auto nMaster = g.addNode(ShaderNodeType::AnimeToonMaster, 600.0f, 118.0f);

    g.connect(nN, 0, nSSS, 0);
    g.connect(nL, 0, nSSS, 1);
    g.connect(nN, 0, nRim, 0);
    g.connect(nV, 0, nRim, 1);
    g.connect(nCol, 0, nMaster, 0);
    g.connect(nSSS, 0, nMaster, 1);
    g.connect(nRim, 0, nMaster, 2);
    return g;
}

ShaderGraph ShaderGraph::makeCelestialHairAngelRingPreset() {
    ShaderGraph g;
    g.name = "CelestialHair_KajiyaAngelRing";
    const auto nN = g.addNode(ShaderNodeType::NormalVector, 26.0f, 30.0f);
    const auto nV = g.addNode(ShaderNodeType::ViewDirection, 26.0f, 150.0f);
    const auto nL = g.addNode(ShaderNodeType::LightDirection, 26.0f, 270.0f);
    const auto nCol = g.addNode(ShaderNodeType::ColorConst, 284.0f, 18.0f, "Twilight Indigo Hair");
    g.nodesMut().back().param0 = {0.14f, 0.18f, 0.44f, 1.0f};
    const auto nSSS = g.addNode(ShaderNodeType::WickedCartoonSSS, 284.0f, 146.0f);
    const auto nHair = g.addNode(ShaderNodeType::KajiyaHairSpecular, 284.0f, 294.0f);
    const auto nMaster = g.addNode(ShaderNodeType::AnimeToonMaster, 598.0f, 114.0f);

    g.connect(nN, 0, nSSS, 0);
    g.connect(nL, 0, nSSS, 1);
    g.connect(nN, 0, nHair, 0);
    g.connect(nV, 0, nHair, 1);
    g.connect(nL, 0, nHair, 2);
    g.connect(nCol, 0, nMaster, 0);
    g.connect(nSSS, 0, nMaster, 1);
    g.connect(nHair, 0, nMaster, 2);
    return g;
}

ShaderGraph ShaderGraph::makeSpiritBladeAuraPreset() {
    ShaderGraph g;
    g.name = "SpiritKatana_VoronoiAura";
    const auto nUv = g.addNode(ShaderNodeType::UV, 26.0f, 36.0f);
    const auto nN = g.addNode(ShaderNodeType::NormalVector, 26.0f, 156.0f);
    const auto nV = g.addNode(ShaderNodeType::ViewDirection, 26.0f, 276.0f);
    const auto nVor = g.addNode(ShaderNodeType::VoronoiNoise, 284.0f, 22.0f);
    const auto nCol = g.addNode(ShaderNodeType::ColorConst, 284.0f, 150.0f, "Sakura Spirit Core");
    g.nodesMut().back().param0 = {1.0f, 0.45f, 0.78f, 1.0f};
    const auto nRim = g.addNode(ShaderNodeType::FresnelRim, 284.0f, 286.0f);
    const auto nMaster = g.addNode(ShaderNodeType::AnimeToonMaster, 598.0f, 118.0f);

    g.connect(nUv, 0, nVor, 0);
    g.connect(nN, 0, nRim, 0);
    g.connect(nV, 0, nRim, 1);
    g.connect(nCol, 0, nMaster, 0);
    g.connect(nVor, 0, nMaster, 1);
    g.connect(nRim, 0, nMaster, 2);
    return g;
}

} // namespace sakura
