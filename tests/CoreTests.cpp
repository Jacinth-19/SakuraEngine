#include "sakura/core/Scene.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool near(float a, float b, float epsilon = 1.0e-4f) {
    return std::abs(a - b) <= epsilon;
}

void testMatrixConventions() {
    using namespace sakura;
    const Mat4 model = translation({3.0f, 2.0f, -1.0f}) * scaling({2.0f, 3.0f, 4.0f});
    const float x = model(0, 0) + model(0, 3);
    const float y = model(1, 1) + model(1, 3);
    const float z = model(2, 2) + model(2, 3);
    require(near(x, 5.0f), "column-major model transform failed for x");
    require(near(y, 5.0f), "column-major model transform failed for y");
    require(near(z, 3.0f), "column-major model transform failed for z");

    const Mat4 view = lookAt({0.0f, 0.0f, 5.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    const float eyeSpaceZ = view(2, 3);
    require(near(eyeSpaceZ, -5.0f), "lookAt did not place the target in front of the camera");

    const Mat4 projection = perspective(radians(60.0f), 16.0f / 9.0f, 0.1f, 100.0f);
    const float nearClipZ = projection(2, 2) * -0.1f + projection(2, 3);
    const float nearClipW = projection(3, 2) * -0.1f;
    const float farClipZ = projection(2, 2) * -100.0f + projection(2, 3);
    const float farClipW = projection(3, 2) * -100.0f;
    require(near(nearClipZ / nearClipW, 0.0f, 1.0e-3f), "Vulkan near plane did not map to zero");
    require(near(farClipZ / farClipW, 1.0f, 1.0e-3f), "Vulkan far plane did not map to one");
}

void testGeneratedSphere() {
    using namespace sakura;
    const MeshData sphere = makeUvSphere(12, 16);
    require(sphere.vertices.size() == 13u * 17u, "UV sphere vertex count is incorrect");
    require(sphere.indices.size() == 12u * 16u * 6u, "UV sphere index count is incorrect");
    for (const Vertex& vertex : sphere.vertices) {
        const float normalLength = std::sqrt(vertex.normal[0] * vertex.normal[0] +
                                             vertex.normal[1] * vertex.normal[1] +
                                             vertex.normal[2] * vertex.normal[2]);
        require(near(normalLength, 1.0f, 1.0e-3f), "UV sphere contains a non-unit normal");
        require(vertex.weights[0] == 1.0f, "UV sphere should have a valid default skin weight");
        require(vertex.uv[0] >= 0.0f && vertex.uv[0] <= 1.0f, "UV sphere has an out-of-range U coordinate");
    }
    for (const std::uint32_t index : sphere.indices) {
        require(index < sphere.vertices.size(), "UV sphere index is outside the vertex buffer");
    }
}

void testDemoSceneAndGpuContracts() {
    using namespace sakura;
    const DemoScene scene = makeDemoScene();
    require(scene.meshes.size() == 1, "demo should share one reusable sphere mesh");
    require(scene.materials.size() >= 8, "demo is missing stylized material variants");
    require(scene.instances.size() >= 25, "demo figure is missing assembled parts");
    for (const DrawInstance& draw : scene.instances) {
        require(draw.mesh < scene.meshes.size(), "draw instance references a missing mesh");
        require(draw.material < scene.materials.size(), "draw instance references a missing material");
    }
    require(sizeof(SceneUniform) == 1040, "SceneUniform size does not match GLSL std140 layout");
    require(sizeof(DrawPushConstants) == 128, "Draw push constants do not match GLSL layout");
    require(sizeof(PostParams) == 96, "Post-process push constants do not match GLSL layout");
}

} // namespace

int main() {
    try {
        testMatrixConventions();
        testGeneratedSphere();
        testDemoSceneAndGpuContracts();
        std::cout << "SakuraEngine core tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "SakuraEngine core test failure: " << error.what() << '\n';
        return 1;
    }
}
